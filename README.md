# RNG box firmware

Firmware for the RNG box: a battery-powered, radio-free Raspberry Pi Pico 2 with a
Waveshare 4.2in V2 e-paper display. Modes: random generators (coin, dice, cards, 1 in N)
seeded from the RP2350 hardware TRNG, a clock with a Y2038 countdown, and Conway's Game of Life.

There is no Wi-Fi or Bluetooth hardware on the device.

## Build
- Arduino IDE with the arduino-pico core (Earle Philhower), board "Raspberry Pi Pico 2".
- Libraries: GxEPD2 (Jean-Marc Zingg), Adafruit GFX.

## Contents
| Folder | Purpose |
|---|---|
| `display_bringup/` | Bench test: full refresh, then 10 partial refreshes with timing over serial |

Copyright (c) 2026 Alec Steinkraus.
