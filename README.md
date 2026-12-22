# stairsLight

**English** | [Česky](README.cs.md)

ESPHome-based controller for **24-step LED stair lighting**. When someone steps
onto the stairs, the steps light up one after another in the direction of travel
(a "wave"), stay on while there is movement, and then fade out step by step in
the same direction.

Built around an **ESP32-C3 Super Mini**, two **PCA9685** 16-channel PWM drivers
and 24 low-side MOSFET outputs, with hardware overcurrent protection. Fully
integrated with **Home Assistant** through the ESPHome native API.

- PCB project (OSHWLab): <https://oshwlab.com/jdobry/schody_v2>
- EasyEDA Pro editor: <https://pro.easyeda.com/editor#id=4f914408ed564361a6282fb96deb09a3>
- Schematic (PDF): [`doc/schematic.pdf`](doc/schematic.pdf)

## Features

- **Directional wave** – bottom trigger lights the stairs upwards, top trigger
  downwards. Fade-out follows the same direction as the switch-on.
- **Per-step state machine** – every step has its own rise/fall timers, so waves
  from both ends can meet, and a step that is fading out is re-lit immediately
  from its current brightness when a new trigger arrives.
- **Activity hold** – the off timer starts only after the last PIR releases, so
  people standing on the stairs never end up in the dark.
- **Perceptual dimming** – brightness is handled in linear perceived space and
  gamma-corrected (γ = 2.2) only when written to PWM.
- **Current spreading** – each channel has a hand-tuned PWM phase so the LED
  strips switch on at different moments within the PWM period, keeping the peak
  supply current low.
- **No beat / moiré** – the two PCA9685 chips intentionally run at different PWM
  frequencies (≈254 Hz and ≈339 Hz).
- **Overcurrent latch** – four comparators watch the current shunts; on
  overload a flip-flop disables all PCA outputs in hardware until re-armed.
- **Night light** – selected steps stay dimly lit when it is dark, in two
  independent groups with their own brightness. Darkness is derived from the sun
  position calculated on the ESP, so it works without Home Assistant.
- **Status LED** – slowly "breathes" while idle, steady while the stairs are lit.
- **Web UI** – built-in ESPHome web server (v3) for standalone use.
- **Everything tunable from Home Assistant** without reflashing.

## Hardware

| Block | Parts | Notes |
|---|---|---|
| MCU | ESP32-C3 Super Mini | Wi-Fi, ESP-IDF framework |
| PWM | 2× PCA9685 (I²C `0x40`, `0x41`) | 12 steps per chip, ch 8 of `0x41` = status LED |
| Outputs | 24× AO3422 N-MOSFET, SS14 flyback diode, indicator LED per channel | low-side switching, connectors CN1–CN6 (4 steps each) |
| Overcurrent | LM2901 quad comparator + SN74LVC1G74 flip-flop | 4 shunt groups: steps 1–6, 7–12, 13–17, 18–24 |
| Power | 5–24 V input, P-MOSFET reverse-polarity protection, LMR33630 buck → 5 V | LED strips are powered from the input voltage |
| Inputs | 2 switch/sensor inputs (top, bottom) with ESD protection, 2 PIR inputs, button SW1 | |
| Extras | OLED header, I²C sensor headers, 74LVC125 buffered aux connector | not used by the current firmware |

### Pin map (ESP32-C3)

| GPIO | Function |
|---|---|
| GPIO8 / GPIO9 | I²C SDA / SCL (400 kHz) |
| GPIO2 | `EN` – clock of the overcurrent latch (arms PCA outputs) |
| GPIO10 | `/OE` sense (PCA Output Enable state) |
| GPIO5 | Bottom switch / sensor (→ wave up) |
| GPIO6 | Top switch / sensor (→ wave down) |
| GPIO1 | Bottom PIR (→ wave up) |
| GPIO20 | Top PIR (→ wave down) |
| GPIO0 | SW1 button (→ fade out) |

### Output enable and overcurrent latch

`EN` (GPIO2) clocks U6 (74LVC1G74), whose `Q#` drives `/OE` of both PCA9685.
The power-on RC and the overcurrent comparators hold `CLR#`, so outputs start
**disabled**. The firmware first sets all channels to off and only then makes a
high → low → high pulse on `EN` (script `pca_arm`). Because `EN` has a pull-up
and idles high, an ESP-only reset never creates a rising edge and can never
re-arm the outputs after an overcurrent trip on its own. Use the
**PCA Re-arm Outputs** button in Home Assistant after fixing the fault.

## Firmware

```
stairsLight.yaml                 main ESPHome configuration
include/stair_outputs.yaml       mapping of steps 1–24 to PCA channels + PWM phases
components/pca9685_manual/       custom PCA9685 component (manual per-channel phase)
secrets.yaml.example             template for secrets.yaml
doc/schematic.pdf                schematic
```

### `pca9685_manual` driver

The firmware uses its own PCA9685 driver in
[`components/pca9685_manual/`](components/pca9685_manual), loaded as an ESPHome
[external component](https://esphome.io/components/external_components/)
(`source: components` in `stairsLight.yaml`). It is **required**: the stock
ESPHome `pca9685` component cannot spread the PWM phases correctly for this
board.

**Why not the stock driver?** Its `linear` phase balancer simply divides the
whole 4096-tick period by the number of used channels, using the range between
the lowest and highest channel number. On this board that has two problems:

- the channels with the highest phases start so late that their pulse wraps
  over the end of the PWM period – and a wrapped pulse glitches visibly every
  time its duty changes, i.e. during every fade;
- the phase follows the channel number, not the physical layout, so the gaps
  and the status LED channel distort the distribution and there is no way to
  set a phase per channel.

The `pca9685_manual` driver is a fork of the stock component that adds:

- `phase_balancer: manual` and a per-channel `phase:` option (every channel must
  have one, otherwise setup fails with an error), so the phases can be laid out
  under the no-wrap constraint below,
- all channels forced to **FULL OFF** in `setup()` (no lit stairs after an
  ESP-only reset), no I²C general-call software reset (would reset both chips),
- only changed channels are written over I²C (quiet bus during 15 ms animation
  ticks),
- inverted channels start in their logical OFF state,
- a warning when a pulse would wrap over the PWM period end.

### Design constraints

These are documented in detail in the YAML comments – keep them in mind when
changing anything:

1. **A pulse must never wrap over the period end** (`phase + duty ≤ 4095`).
   The PCA9685 glitches visibly when a wrapped pulse changes. With the maximum
   brightness limited to 50 % (gamma 2.2 → 891 ticks) the highest phase is 3204,
   and the 12 channels per chip are spread over `0…3204` (≈291 ticks apart).
   Raising the brightness limit requires recomputing the phases in
   `include/stair_outputs.yaml`.
2. **The PWM frequencies of the two chips must differ by > ~50 Hz**, otherwise
   the beat between their independent oscillators is visible at the boundary of
   the two step groups. Mind the prescaler quantisation – compute the *real*
   frequency, not the configured one.

### Build and flash

1. Copy the repository into your ESPHome configuration directory (or use it as
   is with the ESPHome CLI).
2. `cp secrets.yaml.example secrets.yaml` and fill in your Wi-Fi
   credentials and location (`stairs_latitude`, `stairs_longitude` – used only
   for the night light).
3. Compile and flash:

   ```bash
   esphome run stairsLight.yaml
   ```

The device name is set in `substitutions` at the top of `stairsLight.yaml`.

## Home Assistant

### Configuration entities

| Entity | Default | Range |
|---|---|---|
| Active Stair Count | 24 | 1–24 |
| Stair Fade In | 350 ms | 50–5000 ms |
| Stair Fade Out | 600 ms | 50–10000 ms |
| Stair Step Delay (On) | 120 ms | 0–5000 ms |
| Stair Step Delay (Off) | 120 ms | 0–5000 ms |
| Off Delay After Last Trigger | 90 s | 0–300 s |
| Maximum Stair Brightness | 15 % | 2–50 % (perceived) |
| Night Light Mode | Sun | Off / Sun / Always |
| Night Light A Stairs | `1` | stair list, see below |
| Night Light A PWM Duty | 1 % | 0.1–5 % (real PWM duty) |
| Night Light B Stairs | `last` | stair list, see below |
| Night Light B PWM Duty | 1 % | 0.1–5 % (real PWM duty) |

### Night light

- **Mode** – `Sun` lights the selected steps when the sun is below
  `night_sun_elevation` (in `substitutions`, default 0°), `Always` ignores
  darkness (handy for testing), `Off` disables it.
- **Stair list** – numbers, ranges and `last` (the last active step), e.g.
  `1,5-8,last`, or a hex bitmap such as `0x10001` (bit 0 = step 1). An empty list
  disables the group. A step in both groups uses the brighter setting.
- **Time** comes from SNTP, so network access to a time server is needed, but
  Home Assistant is not.
- The normal wave is unaffected: each step shows the brighter of the two levels.

### Controls and sensors

- Buttons: **Trigger Up**, **Trigger Down**, **Turn All Off**, **PCA Re-arm Outputs**
- Binary sensors: Top/Bottom Switch, Top/Bottom PIR, SW1, PCA Output Enable, Dark
- Sensors: Current Direction, Night Light Stairs Map, Max Brightness PWM Duty, Wi-Fi Signal, Uptime

### API actions

| Action | Parameters | Description |
|---|---|---|
| `trigger_up` | `direction: int` (`1` up, `-1` down) | start a wave in the given direction |
| `trigger_down` | – | start a wave downwards |
| `turn_all_off` | – | fade out all lit steps |
| `set_active_stairs` | `count: int` | set the number of installed steps |

Example – light the stairs from an automation:

```yaml
action: esphome.stairslight_trigger_up
data:
  direction: 1
```

## License

[MIT](LICENSE)
