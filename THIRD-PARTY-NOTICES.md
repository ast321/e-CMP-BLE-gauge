# e-CMP Gauge third-party notices

The gauge application uses the MIT License. The following components retain their own licenses. The versions below correspond to the Arduino CLI release profile in `e-CMP-gauge/sketch.yaml`.

## Firmware source and rebuilding

The release ZIP contains a SOURCE.txt file with the matching application source and build instructions. The release page also links to the source. Download the source for your release, extract it and run the Arduino CLI and Python commands in the [build guide](docs/build.md). The profile downloads the listed dependencies. To change the Arduino core, edit the installed profile's core sources and repeat the compile command with `--clean`, then package and flash the rebuilt images. You may modify and relink the LGPL components and reverse engineer the combined firmware to debug those changes.

## Arduino and ESP32

- [Arduino ESP32 core 3.3.12 source package](https://github.com/espressif/arduino-esp32/releases/download/3.3.12/esp32-core-3.3.12.zip) · [Tagged source tree](https://github.com/espressif/arduino-esp32/tree/3.3.12). Copyright Arduino Team, Espressif Systems and contributors. The gauge links the unmodified core, including Wire and Preferences. For portions offered under LGPL 2.1 or later, this distribution uses LGPL 3.0. See licenses/LGPL-3.0.txt and licenses/GPL-3.0.txt. The original LGPL 2.1 text is included in licenses/LGPL-2.1.txt. Individual file notices also apply.
- [ESP-IDF v5.5.5](https://github.com/espressif/esp-idf/tree/v5.5.5) · [ESP32-C3 support package](https://github.com/espressif/arduino-esp32/releases/download/3.3.12/esp32c3-libs-3.3.12.zip). Copyright Espressif Systems and contributors. Espressif's original code is Apache 2.0. See licenses/Apache-2.0.txt and the [component notices](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32c3/COPYRIGHT.html).
- [FreeRTOS Kernel 10.5.1, ESP-IDF port](https://github.com/espressif/esp-idf/tree/v5.5.5/components/freertos). Copyright 2021 Amazon.com, Inc. or its affiliates. MIT, see licenses/FreeRTOS.txt.
- The toolchain supplies Newlib and GCC runtime components. See licenses/Newlib.txt for individual copyright notices and licenses/GPL-3.0.txt and licenses/GCC-Runtime-Exception.txt for the GCC runtime terms.

## Display and telemetry

- [LovyanGFX 1.2.32 source](https://downloads.arduino.cc/libraries/github.com/lovyan03/LovyanGFX-1.2.32.zip). Copyright lovyan03, Bodmer, Adafruit Industries and contributors. See licenses/LovyanGFX.txt for BSD and MIT terms and attributions.
- [NimBLE-Arduino 2.3.8 source](https://downloads.arduino.cc/libraries/github.com/h2zero/NimBLE_Arduino-2.3.8.zip). Ryan Powell, NimBLE-Arduino contributors and Apache Mynewt contributors. See licenses/Apache-2.0.txt and licenses/NimBLE-NOTICE.txt.
- [ArduinoJson 7.4.3 source](https://downloads.arduino.cc/libraries/github.com/bblanchon/ArduinoJson-7.4.3.zip). Copyright 2014–2026 Benoit Blanchon. MIT, see licenses/ArduinoJson.txt.
- DejaVu Sans glyphs were rasterized and subset for the gauge. Copyright Bitstream, Inc. and Tavmjong Bah. The DejaVu changes are public domain. See FONT-LICENSE.txt in the firmware ZIP or [the font license in the sketch](e-CMP-gauge/FONT-LICENSE.txt).

## USB installer

The browser downloads [esptool-js 0.6.0](https://github.com/espressif/esptool-js/tree/v0.6.0) from unpkg when flashing. Copyright Espressif Systems and contributors. See licenses/Apache-2.0.txt.
