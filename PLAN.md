# e-CMP Gauge plan

## Target and scope

Build an Arduino IDE sketch for the ESP32-2424S012C-Y(B) round touchscreen and MeatPi WiCAN Pro. The reference setup is a 50 kWh Peugeot e-2008 with WiCAN Pro 6.0.0-beta.17. The gauge runs from the car’s ignition-switched USB-C port and reads live values from WiCAN over BLE. Broader e-CMP support requires validating the AutoPID mapping and battery scales on other variants.

The display shows SOC, estimated range, battery temperature, recent consumption, and high-voltage battery voltage. Each page has one circular gauge with a large center value. Horizontal swipes slide between pages. Cell minimum, maximum, and delta are deferred. The working cell-voltage PIDs can later be added to WiCAN as custom AutoPID requests.

## Display and setup

- Boot to the SOC gauge. Show a Bluetooth icon when connected, along with **Live**, **No data**, or **Needs more data**. Show a dash when a reading is unavailable.
- Open Setup by holding the center of a gauge. Provide WiCAN scanning and selection, a six-digit passcode keypad, a pairing reset, and pause and reconnect controls. Save the selected adapter and BLE bond across boots.
- Provide a **Simulated data** toggle. It releases the BLE link and drives all five gauges from changing sample values. Label each simulated gauge and keep sample data out of driving history. Start each power cycle in live mode.
- Let the user set a range window of 10–200 km in 5 km steps, defaulting to 50 km. Save the setting across boots.

## Live data and range

- Use the e-208 AutoPID profile for the reference car. The sketch reads the timestamped AutoPID snapshot through the authenticated BLE HTTP tunnel. WiCAN handles vehicle polling.
- Reuse SOC and pack voltage. Confirm vehicle speed, signed pack current, remaining usable battery energy, and battery temperature on the car. Add the custom AutoPID rows documented in the README where signals are missing. Use a verified BMS temperature for the battery temperature gauge.
- Integrate speed and signed pack power from fresh samples while moving. Regeneration reduces net energy used. Skip stationary intervals and telemetry gaps. Keep up to 200 km of history in distance bins and prorate the oldest bin at the selected boundary.
- Calculate estimated range from remaining usable battery energy divided by recent net consumption. Start showing a provisional estimate after 5 km and display history coverage until the selected window fills. Save history periodically using alternating, checksummed flash records.

## Build and verification

1. Install ESP32 board support 3.3.12 and these Arduino libraries: LovyanGFX 1.2.32, NimBLE-Arduino 2.3.8, and ArduinoJson 7.4.3. The [README](README.md) contains the IDE settings, CLI fallback, and AutoPID setup.
2. Verify [e-CMP-gauge.ino](e-CMP-gauge/e-CMP-gauge.ino) for **ESP32C3 Dev Module** with USB CDC enabled. Windows detected the gauge on COM3. Try a normal upload before using the BOOT and RST buttons.
3. On USB, enable **Simulated data** and check every gauge, touch orientation, swipe direction, setup control, and the return to live mode.
4. Pair while parked at home. If WiCAN is invisible, check Bluetooth enablement, other active connections, and Wi-Fi/BLE arbitration. Verify that Home Assistant updates resume when the display powers off or its BLE connection is paused.
5. On a drive, compare live telemetry against a trusted source, confirm current direction during acceleration and regeneration, and verify that the range estimate and history update. Check reconnection beyond home Wi-Fi coverage and history persistence after an ignition cycle. Repeat the ignition-cycle check with normal WiCAN sleep restored.

## Current status

- The editable sketch, simulated gauges, BLE data reader, and rolling history are implemented. Host tests passed for range arithmetic, regeneration, distance windows, and damaged checkpoints.
- ESP32 board support is installed on the development computer. Arduino IDE reported **Missing FQBN**, so the sketch now declares its default target for Arduino CLI and the README documents a command that specifies it explicitly.
- If Library Manager cannot find NimBLE-Arduino, download the [official 2.3.8 ZIP](https://github.com/h2zero/NimBLE-Arduino/archive/refs/tags/2.3.8.zip) and install it through **Sketch → Include Library → Add .ZIP Library…**.
- The ESP32-C3 build and direct USB upload succeeded on the reference display.
- Simulated gauges, page swipes, BLE pairing, and live AutoPID data have been checked. Drive history and range still need on-road verification.
- The [reference AutoPID configuration](wican-autopid-proposed.json) retains the six exported PID rows and adds pack current, remaining energy, pack temperature, and speed. The reference WiCAN needed the shared Custom PID init `ATSP6;ATST96;` for its custom rows.
