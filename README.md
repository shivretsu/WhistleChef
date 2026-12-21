# WhistleChef

**An ESP32 pressure-cooker whistle detection and stove-knob automation prototype by [ShivRetsu](https://www.youtube.com/@shivretsu).**

![Platform: ESP32](https://img.shields.io/badge/Platform-ESP32-blue)
![Firmware: Arduino](https://img.shields.io/badge/Firmware-Arduino-00979D)
![Status: Experimental prototype](https://img.shields.io/badge/Status-Experimental-orange)

A hobbyist electronics project exploring sound detection, local Wi-Fi control, 3D printing and servo-driven mechanical automation. WhistleChef detects pressure-cooker whistles and is intended to turn a stove knob off after a configured count.

> [!WARNING]
> Experimental prototype only — not a certified gas safety device. Never leave a gas stove unattended. Test only with gas disconnected or on an independent bench fixture.

## Watch the complete build

[![Watch the WhistleChef build on YouTube](https://i.ytimg.com/vi/O7Re2mQCrXs/maxresdefault.jpg)](https://www.youtube.com/watch?v=O7Re2mQCrXs)

[**Watch the full tutorial on YouTube**](https://www.youtube.com/watch?v=O7Re2mQCrXs) — 3D modelling, printing, electronics, programming, calibration and demonstration.

## Features

- Pressure-cooker whistle detection using an analog microphone and ESP32.
- Configurable whistle count and local Wi-Fi dashboard.
- QR-code setup and OLED status display.
- Servo calibration controls and custom 3D-printed base and gripper.

## Project files

- [`WhistleChef.ino`](WhistleChef/WhistleChef.ino) — Arduino firmware, including the web dashboard.
- [`qrcode.c`](WhistleChef/qrcode.c) and [`qrcode.h`](WhistleChef/qrcode.h) — bundled QR-code library; original copyright and MIT license notices retained.
- [`Gripper.stl`](3D%20Models/Gripper.stl) — original gripper model.
- [`WhistleChef Base.stl`](3D%20Models/WhistleChef%20Base.stl) — original base model.

## Wiring diagram

![WhistleChef wiring diagram](docs/WhistleChef_Larger_ESP32.png)

[Editable SVG](docs/WhistleChef_Larger_ESP32.svg)

The project owner has confirmed the wiring shown, including the microphone and OLED at 3.3 V and servo power from the ESP32 board's 5 V pin.

| Component | Terminal | ESP32 connection |
| --- | --- | --- |
| Analog microphone | AO | GPIO 34 |
| Analog microphone | VCC | 3.3 V |
| Analog microphone | GND | GND |
| SSD1306 OLED | SDA | GPIO 21 |
| SSD1306 OLED | SCL | GPIO 22 |
| SSD1306 OLED | VCC | 3.3 V |
| SSD1306 OLED | GND | GND |
| DS3230 servo | Signal | GPIO 18 |
| DS3230 servo | V+ | Board 5 V |
| DS3230 servo | GND | GND |

The signal GPIOs match the firmware. Pin positions in the illustration are logical, not a physical header pinout. Confirmation of the prototype wiring is not an independent electrical safety assessment: verify the module ratings and board 5 V rail's ability to handle servo peak/stall current.

## Software dependencies

- ESP32 Arduino board support (WiFi, WebServer, DNSServer, Preferences and Wire)
- arduinoFFT
- Adafruit GFX Library
- Adafruit SSD1306
- ESP32Servo

The QR-code library is included in the sketch directory. Exact dependency versions and build compatibility have not been verified.

The setup access-point password in this repository is a placeholder. Replace it with a unique password before use and do not commit personal Wi-Fi credentials. Do not expose the local dashboard to the internet.

## Getting started (bench testing only)

1. Open the [Arduino sketch](WhistleChef/WhistleChef.ino) in the Arduino IDE, keeping the bundled QR-code library in the sketch directory.
2. Install the ESP32 board support and software dependencies listed above. Select the board matching your actual hardware.
3. Replace the setup access-point password placeholder before compiling. Verify library compatibility and compile the sketch for your board.
4. Review the wiring diagram and power requirements before connecting hardware. Use an independent bench fixture, not an operating gas appliance, when evaluating the dashboard, whistle detection and calibration.

These are general setup notes, not a validated installation procedure. Exact dependency versions, electrical safety and reliable operation have not been independently verified.

## Safety and limitations

This is an experimental prototype, not a certified gas safety device. Do not rely on it to prevent fires, gas leaks, or overcooking. Never leave an operating gas stove unattended. Test only with gas disconnected or on an independent bench fixture. Consult a qualified professional before any gas appliance modification.

## Licensing

No project-wide license has been selected. Third-party source notices remain in their original files.

## Follow the project

Subscribe to [ShivRetsu on YouTube](https://www.youtube.com/@shivretsu) for DIY electronics, ESP32 projects, 3D printing and engineering builds.

**SHIVRETSU — Where Innovation Gets Wired.**
