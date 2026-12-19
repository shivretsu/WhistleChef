# WhistleChef

A hobbyist ESP32 prototype by ShivRetsu that detects pressure-cooker whistles and is intended to turn the stove knob off after a configured count. It features a local Wi-Fi dashboard, QR-code setup, an OLED status display, and calibration controls.

## Project files

- `WhistleChef/WhistleChef.ino` — Arduino firmware, including the web dashboard.
- `WhistleChef/qrcode.c` and `WhistleChef/qrcode.h` — bundled QR-code library; original copyright and MIT license notices retained.
- `3D Models/Gripper.stl` — original gripper model.
- `3D Models/WhistleChef Base.stl` — original base model.

## Wiring diagram

![WhistleChef wiring diagram](docs/WhistleChef_Larger_ESP32.png)

[Editable SVG](docs/WhistleChef_Larger_ESP32.svg)

The project owner has confirmed the wiring shown, including the microphone and OLED at 3.3 V and servo power from the ESP32 board's 5 V pin. The asterisks and dashed lines in the approved artwork reflect the earlier uncertainty about supply wiring, not a different connection.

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

## Safety and limitations

This is an experimental prototype, not a certified gas safety device. Do not rely on it to prevent fires, gas leaks, or overcooking. Never leave an operating gas stove unattended. Test only with gas disconnected or on an independent bench fixture. Consult a qualified professional before any gas appliance modification.

## Licensing

No project-wide license has been selected. Third-party source notices remain in their original files.
