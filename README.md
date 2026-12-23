# e-CMP Gauge

Arduino firmware for the **ESP32-2424S012C-Y(B)** round touchscreen to act as additional gauge giving more information than car own display.

This project relies on **MeatPi WiCAN Pro OBD2 adapter** Autopid functionality so it will not work with generic OBD2 adapter. Gauge doesn't have direct access to car OBD2 bus, that's handled by WiCAN adapter. WiCAN transfers values read by Autopid to Home Assistant, MQTT server etc. And in this case over BLE to the gauge.

Tested with **WiCAN Pro 6.0.0-beta.17** firmware and **2023 pre-facelift Peugeot e-2008**. The provided WiCAN json file should also work for e-208, Corsa-e and Mokka-e. Other models may need different configuration to WiCAN.

List of parts needed:
- **ESP32-2424S012C-Y(B)** round touchscreen display (eBay, Aliexpress...)
- **MeatPi WiCAN Pro** OBD2 adapter [WiCAN Pro product page](https://www.meatpi.com/products/wican-pro/)
- **OBD2 extension cable** to allow WiCAN to be permanently intalled and car plastic covers put back in place

## Gauge views

<table>
  <tr>
    <td align="center" valign="top"><img src="installer/images/gauge-soc.png" width="220" alt="SOC gauge showing 38.2 percent"><br><strong>SOC</strong> shows the traction battery’s state of charge as a percentage.</td>
    <td align="center" valign="top"><img src="docs/images/gauge-range.png" width="220" alt="Range gauge showing 93 km"><br><strong>RANGE</strong> estimates the distance left using remaining battery energy and recent average consumption.</td>
  </tr>
  <tr>
    <td align="center" valign="top"><img src="docs/images/gauge-consumption.png" width="220" alt="Instant consumption gauge showing No data and a 2-second averaging window"><br><strong>CONS</strong> shows recent consumption in kWh/100 km using a rolling average of 2 seconds by default. A dash appears when the reading is unavailable, such as when parked.</td>
    <td align="center" valign="top"><img src="docs/images/gauge-avg-consumption.png" width="220" alt="Average consumption gauge showing 16.4 kWh per 100 km"><br><strong>AVG CONS</strong> shows net consumption over the selected driving distance, which defaults to 50 km.</td>
  </tr>
  <tr>
    <td align="center" valign="top"><img src="docs/images/gauge-energy.png" width="220" alt="Remaining battery energy gauge showing 15.2 kWh"><br><strong>KWH</strong> shows the energy remaining in the traction battery.</td>
    <td align="center" valign="top"><img src="docs/images/gauge-battery-temp.png" width="220" alt="Battery temperature gauge showing 2 degrees Celsius"><br><strong>BATT TEMP</strong> shows traction battery pack temperature in °C.</td>
  </tr>
  <tr>
    <td align="center" valign="top"><img src="docs/images/gauge-hv-voltage.png" width="220" alt="High-voltage battery gauge showing 390 volts"><br><strong>HV VOLT</strong> shows traction battery pack voltage in volts.</td>
    <td align="center" valign="top"><img src="docs/images/gauge-hv-current.png" width="220" alt="High-voltage battery current gauge showing 16 amps"><br><strong>HV CURR</strong> shows signed pack current in amps. Positive current means discharge, and negative current means energy is flowing into the pack.</td>
  </tr>
</table>

## Install or update over USB

The browser installer runs in desktop Chrome or Edge. Connect the display with a USB data cable, then choose **Install** for a new display or **Update** to keep an existing gauge's settings and drive history.

Use the [online installer](https://ast321.github.io/e-CMP-BLE-gauge/) when it is available. You can also download the versioned **firmware ZIP** from [GitHub Releases](https://github.com/ast321/e-CMP-BLE-gauge/releases). Extract it, open a terminal in the extracted folder, and run:

```powershell
python -m http.server 8000 --bind 127.0.0.1
```

Open [the local installer](http://127.0.0.1:8000/) in Chrome or Edge while the server is running. The buttons require the HTTP address. The installer uses the firmware from the ZIP and downloads the USB flashing library when you select Install or Update.

### Build a preview or publish a release

The installer source and its SOC image are in `installer/`. The other screenshots are in `docs/images/`. A local build puts generated binaries, the firmware ZIP, and the assembled installer under the ignored `.build/` directory.

To build and test locally, run these commands from the repository root with Arduino CLI and Python on your PATH:

```powershell
arduino-cli compile --profile release --build-path .build/arduino e-CMP-gauge
python tools/package_firmware.py preview .build/arduino/e-CMP-gauge.ino.merged.bin .build/arduino/e-CMP-gauge.ino.bin
python -m http.server 8000 --bind 127.0.0.1 --directory .build/release/preview/site
```

On GitHub, you can run **Actions → Firmware release → Run workflow** on the default branch to build a preview ZIP. Download it from the run's **Artifacts**.

To publish a release, commit and push the source, then push a version tag from the commit you want to ship. For example, run the following from the checked-out release commit:

```powershell
git tag -a v0.1.0 -m "e-CMP Gauge v0.1.0"
git push origin v0.1.0
```

The workflow builds with the pinned `release` profile in `sketch.yaml` and attaches `e-CMP-gauge-v0.1.0-firmware.zip` to the release. GitHub adds the tagged source archives automatically. Tags such as `v0.1.0-beta.1` create prereleases. Release downloads from a private repository are available to people with repository access. [GitHub Releases documentation](https://docs.github.com/en/repositories/releasing-projects-on-github/about-releases)

To enable the public browser installer when the repository is public:

1. Select **GitHub Actions** as the source in **Settings → Pages**.
2. In **Settings → Environments → github-pages**, allow deployments from release tags matching `v*` if deployment restrictions are enabled.
3. In **Settings → Secrets and variables → Actions → Variables**, add the repository variable `PUBLISH_INSTALLER` with value `true`.

The workflow deploys the installer from the latest stable release ZIP. If that release already exists, rerun its workflow to deploy it. [GitHub Pages workflow configuration](https://docs.github.com/en/pages/getting-started-with-github-pages/using-custom-workflows-with-github-pages)

## Build and upload with Arduino IDE

1. In Arduino IDE, add the [Espressif board index](https://espressif.github.io/arduino-esp32/package_esp32_index.json) under **File → Preferences → Additional boards manager URLs**. Install **esp32 by Espressif Systems 3.3.12** in Boards Manager.
2. In Library Manager install **LovyanGFX 1.2.32**, **NimBLE-Arduino 2.3.8**, and **ArduinoJson 7.4.3**. These are the target versions for the first hardware build.
3. Open `e-CMP-gauge/e-CMP-gauge.ino`. Choose **ESP32C3 Dev Module**, **4 MB flash**, **USB CDC On Boot → Enabled**, and **Default 4MB with spiffs**. Select the gauge's USB serial port. Windows detected it as **COM3** on the development computer.
4. Click **Verify**, then **Upload**. Use normal upload first. If the uploader cannot connect to the bootloader, hold **BOOT**, briefly press **RST**, then release **BOOT**. Select the newly enumerated port if it changes and retry. A normal reset starts the flashed sketch.

The sketch uses the board's native USB and drives the display with LovyanGFX and the CST816 touchscreen over I²C. The wiring lives in `Board.h`. [Board reference](https://github.com/edwinm/kitchen-timer-for-esp32-c3-1.28-round-display)

If Arduino IDE still reports **Missing FQBN** with the core installed, close the sketch window and reopen `e-CMP-gauge/e-CMP-gauge.ino` from **File → Open**. Confirm that the toolbar in that window shows **ESP32C3 Dev Module**. The project also declares the default target in `sketch.yaml` for Arduino CLI. To bypass the IDE's board selector, run this from the project directory using the CLI bundled with a per-user Arduino IDE installation.

```powershell
& "$env:LOCALAPPDATA\Programs\arduino-ide\resources\app\lib\backend\resources\arduino-cli.exe" --config-file "$env:USERPROFILE\.arduinoIDE\arduino-cli.yaml" compile --fqbn "esp32:esp32:esp32c3:CDCOnBoot=cdc" .\e-CMP-gauge
```

## Use on the bench or in the car

- Swipe left or right to cycle through gauges. Hold the center of a gauge to open **Setup**.
- Scroll up or down in **Setup** to reach the range and consumption settings. In **Gauge pages**, tap a checkbox to show or hide a gauge. Hold the two-line handle on the left, then drag the row up or down to reorder it. Hold the row near the top or bottom of the list to scroll while dragging. Order and visibility save automatically, and at least one gauge stays visible. **Restore defaults** at the bottom of the list restores the original order and enables all gauges. On startup, the display opens the first visible gauge in the saved order.
- Slide up on a gauge to brighten the display, or down to dim it. The backlight has a visible minimum, and the gauge saves the setting shortly after the adjustment.
- In **Setup → Rotation**, choose **0°**, **90°**, **180°**, or **270°**. The display and touch controls rotate immediately, and the selection is saved.
- In Setup, turn **Simulated data** on to see the visible gauges update without a WiCAN connection. Every gauge shows **SIMULATED**. The display releases BLE while simulation runs and keeps real driving history intact. Turn the option off to return to live mode. Each power-up starts in live mode.
- The Bluetooth icon indicates a BLE connection. **Live** means the current page can show a valid reading. **No data** means a required reading is missing, invalid, or stale. **Needs more data** means a calculated gauge is waiting for enough valid driving history. A dash replaces any unavailable reading.
- In **Setup → Bluetooth → Scan**, choose the adapter and enter its passcode when prompted. The display remembers the selection and bond. Use **Pause** to release BLE while the display stays powered. Use **Reconnect** to retry immediately after a failure.
- In **Setup → Range window**, choose 10–200 km in 5 km steps for **AVG CONS** and **RANGE**, then tap the back arrow to save. The default is 50 km. A provisional estimate becomes available after 5 km of valid driving.
- In **Setup → Consumption window**, choose 1–60 seconds for **CONS**, then tap the back arrow to save. The default is 2 seconds.
- Scroll to **Battery SOH** in Setup and tap it to see the battery state of health. The button reads the WiCAN `SOH` percentage and shows **No data** if the reading is unavailable.
- Scroll to **Reset drive data** in Setup and tap **Reset** to clear the saved driving history and current consumption window. The display starts collecting again as you drive.

## WiCAN setup and AutoPID signals

Enable Bluetooth and the BLE HTTP tunnel on the WiCAN. The display reads `GET /api/autopid` over the authenticated BLE tunnel and uses WiCAN timestamps to age out readings. WiCAN handles vehicle polling. [BLE settings](https://docs.meatpi.com/wican-pro/connectivity/bluetooth/) · [BLE HTTP tunnel](https://docs.meatpi.com/wican-pro/reference/ble-api/http-over-ble/) · [AutoPID API](https://docs.meatpi.com/wican-pro/reference/http-api/vehicle/)

From a browser on the same Wi-Fi network, open the timestamped snapshot to inspect the exact inputs the display sees. The flat snapshot lists the latest values, while the configuration endpoint lists the configured PIDs and polling groups. Use **Pause** in the display's Bluetooth menu if the BLE connection suspends Wi-Fi. Substitute your WiCAN's current IP address if it changes. [Timestamped snapshot](http://WICAN_IP_ADDRESS/api/autopid) · [Flat values](http://WICAN_IP_ADDRESS/api/autopid/data) · [PID configuration](http://WICAN_IP_ADDRESS/api/autopid/config)

### Peugeot e-2008 reference setup

### Add the four custom PIDs

[Peugeot-e-2008.json](Peugeot-e-2008.json) contains only the extra PID entries for the 50 kWh reference car. **Raw Config applies the entire configuration.** Keep the existing document open while adding the entries. [WiCAN AutoPID setup](https://docs.meatpi.com/wican-pro/vehicle-data/autopid/#the-parameters-page)

1. Save a backup of your current Raw Config. Select the **Peugeot e-208** profile in WiCAN if it is not already active. Confirm that it includes `SOC`, `SOH` and `HV_V`. [WiCAN e-208 profile](https://github.com/meatpiHQ/wican-fw/blob/main/vehicle_profiles/peugeot/e-208.json)
2. In **Automate → Parameters**, keep the enabled `default` group (5000 ms on the reference car). Create or reuse an enabled group named `drive` with a 1000 ms period. Assign the existing `HV_V` row to `drive` and set its row period to 0 so it inherits the group period. Save these changes.
3. Open **Raw Config** and find the top-level `"pids": [ ... ]` array. After its last PID object’s closing `}`, add a comma. Paste the four objects from the linked JSON before the array’s closing `]`. Omit only the file’s outermost `[` and `]`. Keep each inner `parameters` array intact. Skip any entries already configured and use commas only between objects.
4. Keep the existing profile rows, groups, filters and Home Assistant destination. Apply the complete document. The original six-row profile plus all four additions gives ten PID rows.

In the WiCAN **AutoPID settings**, enable custom polling (`custom_enabled`) and set **Custom PID init** (`custom_init`) to `ATSP6;ATST96;`. This initializes the CAN protocol and timeout for the custom rows. The per-row `init` strings in Raw Config select each ECU. These are separate settings, so restore **Custom PID init** as well if you migrate the Raw Config to another WiCAN. [AutoPID settings on this WiCAN](http://WICAN_IP_ADDRESS/api/settings/autopid)

If you already have a working `VehicleSpeed` reading in km/h, you can skip `SPEED_KMH` and put `VehicleSpeed` in the 1 s group. The table below also supports manual entry through the custom PID editor. Check the readings with the vehicle parked in **READY**.

| Parameter name | Unit | Request | TX / RX | WiCAN expression to verify |
|---|---|---|---|---|
| `PACK_CURRENT_A` | A | `22D8161` | `6B4 / 694` | `[B4:B7]/64-1200` |
| `REMAINING_KWH` | kWh | `22D8651` | `6B4 / 694` | `[B4:B5]/64` |
| `PACK_TEMP_C` | degC | `22D8771` | `6B4 / 694` | `B4-40` |
| `SPEED_KMH` | km/h | `22D4021` | `6A2 / 682` | `[B4:B5]/128` |

Use the corresponding header, flow-control header, and response filter in each custom row. For example, the BMS row initialization is `ATSH6B4;ATFCSH6B4;ATFCSD300000;ATFCSM1;ATCRA694;`. For speed use `ATSH6A2;ATFCSH6A2;ATFCSD300000;ATFCSM1;ATCRA682;`. If your editor has a separate response header field, enter the RX address there. [e-CMP reference implementation](https://github.com/nickn17/evDash/blob/master/src/CarPeugeotE208.cpp) · [WiCAN 50 kWh e-CMP example](https://github.com/meatpiHQ/wican-fw/blob/main/vehicle_profiles/opel/mokka-e.json)

Use WiCAN's **Test** action for each added row and compare the readings with the car or a trusted OBD app before using the estimate. Confirm that current is positive under acceleration and negative during regeneration. The temperature page uses the dedicated `PACK_TEMP_C` signal because published references disagree about whether the stock `BATT_TEMP` parameter is pack or ambient temperature. If a valid `HV_KWH_R` is already available with unit Wh or kWh, the display can also use it for remaining energy. The current and speed expressions follow the measurements in the e-CMP car file. [e-CMP diagnostic signal reference](https://github.com/EsaHub/EscoEvObdScanner/blob/main/EscoEvObdScanner/cars/stellantis-ecmp.json)

### What to verify for another e-CMP vehicle

- Keep the vehicle's own WiCAN profile. Verify its protocol, ECU addresses, PID requests, and decode expressions, then map its readings to the names and units the firmware expects. The custom PID list is vehicle-specific.
- The firmware expects `SOC` (%), `HV_V` (V), `PACK_TEMP_C` (°C), `PACK_CURRENT_A` (A, discharge positive), `SPEED_KMH` or `VehicleSpeed` (km/h), and `REMAINING_KWH` (kWh) or `HV_KWH_R` with its unit set to Wh or kWh. The name mapping is fixed in the decoder. Select and configure the vehicle profile in WiCAN.
- The decoder currently accepts 200–500 V and up to 60 kWh remaining. The voltage gauge uses a 300–450 V arc. Validate these limits and the temperature, range, and consumption scales against each supported pack variant.
- **HV CURR** displays signed pack current on a −100 to +300 A arc. **KWH** uses a 0–50 kWh arc by default. If the vehicle's AutoPID profile publishes a valid `PACK_CAPACITY_KWH` value in kWh, that value sets the upper limit.

## Range and commissioning

Range is remaining battery energy divided by recent net driving consumption. The display integrates speed and pack power while moving. Regeneration reduces the net energy used. Stopped intervals and telemetry gaps are skipped. The newest 200 km are retained in distance bins and the oldest bin of the selected window is prorated. History is saved periodically to alternating, checksummed flash records. An abrupt shutdown can discard the most recent unsaved samples.

**CONS** divides net energy used by moving distance in the selected time window. Its arc spans −50 to +100 kWh/100 km. It shows a dash below 1 km/h and waits for a full window of valid telemetry after startup or a telemetry gap. A negative reading indicates net regeneration.

First try the BLE scan while parked at home. WiCAN may temporarily pause Wi-Fi and Home Assistant updates while the BLE connection is active, depending on its radio arbitration settings. Pause Bluetooth on the display or power it off and check that Home Assistant updates resume. Verify live logging and reconnection on a drive, then repeat the ignition-cycle check with normal WiCAN sleep restored. [WiCAN radio arbitration](https://docs.meatpi.com/wican-pro/connectivity/wifi/#wifi-and-bluetooth-radio-arbitration)

The host-side test in `tests/drive_history.cpp` uses standard C++17 and checks startup, range arithmetic, regen, distance and time windows, and damaged checkpoints. The reference setup has displayed live AutoPID data over BLE. Drive history, the consumption and range estimates, and compatibility with other e-CMP variants still need on-road validation.

## License

See [third-party notices and dependency sources](THIRD-PARTY-NOTICES.md) for the Arduino core, display, Bluetooth and installer components. Each firmware ZIP includes these notices, license texts and a `SOURCE.txt` file linking to the application source and build instructions.

The original software, documentation and gauge photographs are © 2026 ast321 and distributed under the [MIT License](LICENSE). The embedded DejaVu Sans glyphs retain their [font license](e-CMP-gauge/FONT-LICENSE.txt). Third-party libraries and the WiCAN vehicle profile retain their respective licenses.
