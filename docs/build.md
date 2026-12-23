# Building e-CMP Gauge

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

## Build a preview or publish a release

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
