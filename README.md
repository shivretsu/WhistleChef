# WhistleChef

A hobbyist ESP32 prototype by ShivRetsu that detects pressure-cooker whistles and is intended to turn the stove knob off after a configured count. It features a local Wi-Fi dashboard, QR-code setup, an OLED status display, and calibration controls.

## Project files

- `WhistleChef/WhistleChef.ino` — Arduino firmware, including the web dashboard.
- `WhistleChef/qrcode.c` and `WhistleChef/qrcode.h` — bundled QR-code library; original copyright and MIT license notices retained.
- `3D Models/Gripper.stl` — original gripper model.
- `3D Models/WhistleChef Base.stl` — original base model.

## Software dependencies

- ESP32 Arduino board support (WiFi, WebServer, DNSServer, Preferences and Wire)
- arduinoFFT
- Adafruit GFX Library
- Adafruit SSD1306
- ESP32Servo

The QR-code library is included in the sketch directory. Exact dependency versions and build compatibility have not been verified.

The setup access-point password in this repository is a placeholder. Replace it with a unique password before use and do not commit personal Wi-Fi credentials. Do not expose the local dashboard to the internet.

## Safety and limitations

This is an experimental prototype, not a certified gas safety device. Do not rely on it to prevent fires, gas leaks, or overcooking. Never leave an operating gas stove unattended. Test only with gas disconnected or on an independent bench fixture. Consult a qualified professional before any gas appliance modification.

## Licensing

No project-wide license has been selected. Third-party source notices remain in their original files.
