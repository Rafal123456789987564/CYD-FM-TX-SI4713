# CYD FM TX · SI4713

**V7 | ESP32-2432S028R-class CYD | 320 × 240 | FM + RDS + audio FFT**

A touchscreen FM transmitter controller for the SI4713, derived from the CYD FM receiver interface. Source available for noncommercial projects only. **Sale and commercial use of the licensed project are prohibited.** See [LICENSE](LICENSE). This is not OSI-defined open source.

**[English technical manual (PDF)](docs/CYD_FM_TX_V7_Documentation_EN.pdf)** · **[Full Polish manual (PDF)](docs/CYD_FM_TX_V7_Dokumentacja_PL.pdf)** · [Polish quick start](docs/README_PL.md) · [Wiring diagram (SVG)](docs/wiring.svg) · [Changelog](CHANGELOG.md)

## Features

- 87.50–108.00 MHz, 50 kHz fine and 500 kHz coarse tuning.
- SI4713 output setpoint 88–115 dBµV in 1 dB steps, with RF readback; TX OFF sets RF power to zero. Setpoint can be changed while off.
- RDS PS (8 characters), RadioText (64 characters), PI; QWERTY editor with punctuation, cursor, key repeat.
- 24 presets: frequency, RF power, PS, RT, PI, stereo and mute. Tap to select, double tap to recall, ADD to overwrite.
- GPIO35 audio monitoring: 1024-point FFT and 0–20 kHz waterfall, nominal sampling 48 kHz. Separate from transmitted audio.
- LINE / MIC / MIC MAX sensitivity, stereo/mono, mute; NVS persistence and five-point touch calibration.

> **RF warning:** V7 automatically starts transmitting on every boot, including after TX OFF. First test in a suitable shielded RF setup or correctly matched and terminated test arrangement; comply with local radio rules. A power setpoint in dBµV is not radiated ERP. No compliance certification is claimed.

## Connections

![Wiring diagram](docs/wiring.svg)

| ESP32 CYD | SI4713 module |
|---|---|
| GPIO19 | SDA / SDIO |
| GPIO18 | SCL / SCLK |
| GPIO23 | RST / RESET |
| GND | GND |
| Regulated supply per module specification | VIN / VCC |

Use 3.3 V logic. Verify the specific breakout's supply voltage and I²C mode/address straps; do not assume all modules have a regulator or level shifting. Do not insert an SD card: the control pins overlap its SPI bus. Connect audio directly to the module LIN/RIN or its audio jack; GPIO35 is for visualization only. Never apply negative voltage or 5 V to the ESP32 ADC. The original physical microphone divider values were not documented in V7/V62; verify them on your hardware. See the PDF for optional battery/USB sensing and internal LCD/touch pins.

## Build and flash

Install VS Code with PlatformIO (or PlatformIO Core). Open the folder containing `platformio.ini` and run:

```powershell
pio run -e cyd
pio run -e cyd -t upload --upload-port COM3
pio device monitor -p COM3 -b 115200
```

Replace COM3 with your transmitter's port. Default environment: `cyd` (LovyanGFX 1.2.7); alternative `cyd_tft` is included but not validated. Use the five-point calibration on first boot. `!off` stops RF until next boot, `!status` reads RF status and `!audio` checks audio properties.

## Audio

LINE = 636 mV peak; MIC = 190 mV peak; MIC MAX uses the same 190 mV input setting plus internal compressor gain of 20 dB with threshold −30 dBFS and limiter enabled. This is not a microphone bias supply. A bare electret generally requires a suitable bias and preamplifier. Audio mode is global, not part of a preset.

## Verification / limitations

The source files are preserved byte-for-byte from the V7 package. Earlier V3 serial logs show actual tune/power readback and the project owner reported successful operation; the V7 full build and hardware verification are not independently confirmed. Exact AliExpress module pin order, mic circuit, antenna ERP and battery divider implementation must be verified by the builder. RDS character rendering depends on receiver character mapping. The waterfall is not a calibrated spectrum analyzer.

## License and references

See [LICENSE](LICENSE), [THIRD_PARTY.md](THIRD_PARTY.md), and [technical references](docs/REFERENCES.md). Review original authorship and third-party license obligations before publishing or distributing binaries. No firmware binary or certification is provided.
