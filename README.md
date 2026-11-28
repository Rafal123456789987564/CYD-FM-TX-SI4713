# CYD FM TX · SI4713

**V7 | ESP32-2432S028R-class CYD | 320 × 240 | FM + RDS + audio FFT**

A touchscreen FM transmitter controller for the SI4713, derived from the CYD FM receiver interface. Source available for noncommercial projects only. **Sale and commercial use of the licensed project are prohibited.** See [LICENSE](LICENSE). This is not OSI-defined open source.

[Polish quick start](docs/README_PL.md) · [Wiring diagram](docs/wiring.svg) · [Technical references](docs/REFERENCES.md) · [Third-party licenses](THIRD_PARTY.md)

## Features

- 87.50–108.00 MHz, 50 kHz fine and 500 kHz coarse tuning.
- SI4713 output setpoint 88–115 dBµV in 1 dB steps; TX OFF sets RF power to zero. Setpoint can be changed while off.
- RDS PS (8 characters), RadioText (64 characters), PI; QWERTY editor with punctuation, cursor, key repeat.
- 24 presets: frequency, RF power, PS, RT, PI, stereo and mute.
- GPIO35 audio monitoring: 1024-point FFT and 0–20 kHz waterfall, nominal sampling 48 kHz. Separate from transmitted audio.
- LINE / MIC / MIC MAX sensitivity, stereo/mono, mute; NVS persistence and five-point touch calibration.

> RF warning: V7 automatically starts transmitting on every boot. First test in a suitable shielded RF setup or correctly matched and terminated test arrangement; comply with local radio rules. A power setpoint in dBµV is not radiated ERP.

## Connections

![Logical wiring diagram](docs/wiring.svg)

| ESP32 CYD | SI4713 module |
|---|---|
| GPIO19 | SDA / SDIO |
| GPIO18 | SCL / SCLK |
| GPIO23 | RST / RESET |
| GND | GND |
| Regulated supply per module specification | VIN / VCC |

Use 3.3 V logic. Verify the specific breakout's supply voltage and I²C mode/address straps. Do not insert an SD card: the control pins overlap its SPI bus. Connect audio directly to the module LIN/RIN or its audio jack; GPIO35 is for visualization only.

## Build and flash

Install PlatformIO and run from the project folder:

```powershell
pio run -e cyd
pio run -e cyd -t upload --upload-port COM3
pio device monitor -p COM3 -b 115200
```

## Audio

LINE = 636 mV peak; MIC = 190 mV peak; MIC MAX uses the same 190 mV input setting plus internal compressor gain of 20 dB and limiter. A bare electret generally requires a suitable bias and preamplifier.

## Status

See [CHANGELOG.md](CHANGELOG.md). The complete source archives and English/Polish PDF manuals are pending upload. V7 full build and hardware verification are not independently confirmed.
