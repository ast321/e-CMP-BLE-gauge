const installButton = document.querySelector("#install");
const updateButton = document.querySelector("#update");
const status = document.querySelector("#status");
const progress = document.querySelector("#progress");
const partitionAddress = 0x8000;
const partitionTableSize = 0xc00;
const appAddress = 0x10000;
const appSize = 0x140000;

function setBusy(busy) {
  installButton.disabled = busy;
  updateButton.disabled = busy;
}

async function fetchFirmwareFile(name) {
  const response = await fetch(`./firmware/${name}`, { cache: "no-cache" });
  if (!response.ok) throw new Error(`Could not load ${name} (HTTP ${response.status}).`);
  return response;
}

async function flash(action, metadata) {
  setBusy(true);
  status.textContent = "Select the gauge’s USB serial port.";
  progress.hidden = true;
  let transport;
  let written = false;
  try {
    const port = await navigator.serial.requestPort();
    status.textContent = "Loading firmware…";
    const firmware = metadata[action];
    const response = await fetchFirmwareFile(firmware.file);
    const data = new Uint8Array(await response.arrayBuffer());
    const address = action === "install" ? 0 : appAddress;
    if (data.length !== firmware.bytes || data.length > appAddress + appSize - address || data[0] !== 0xe9) {
      throw new Error("The firmware download has an unexpected format or size.");
    }
    const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", data));
    const sha256 = Array.from(digest, byte => byte.toString(16).padStart(2, "0")).join("");
    if (sha256 !== firmware.sha256) {
      throw new Error("The firmware checksum did not match. Reload this page and try again.");
    }

    const { ESPLoader, Transport } = await import("https://unpkg.com/esptool-js@0.6.0/bundle.js").catch(() => {
      throw new Error("Could not download the USB flashing library. Check your internet connection and try again.");
    });
    status.textContent = "Connecting to the gauge…";
    transport = new Transport(port);
    const loader = new ESPLoader({ transport, baudrate: 115200 });
    await loader.main();
    if (loader.chip.CHIP_NAME !== "ESP32-C3" || await loader.detectFlashSize() !== "4MB") {
      throw new Error("Select the gauge with an ESP32-C3 and 4 MB of flash.");
    }
    if (action === "update") {
      const layoutMd5 = await loader.flashMd5sum(partitionAddress, partitionTableSize);
      if (layoutMd5.toLowerCase() !== metadata.partitionTableMd5) {
        await loader.after("hard_reset");
        throw new Error("The display has a different flash layout. Use Install if you want to replace it.");
      }
    } else if (!window.confirm("Install e-CMP Gauge and clear the display’s saved settings and drive history?")) {
      await loader.after("hard_reset");
      status.textContent = "Installation cancelled.";
      return;
    }

    status.textContent = "Writing firmware. Keep the display connected.";
    progress.value = 0;
    progress.hidden = false;
    await loader.writeFlash({
      fileArray: [{ data, address }],
      flashMode: "keep",
      flashFreq: "keep",
      flashSize: "keep",
      eraseAll: false,
      compress: true,
      calculateMD5Hash: () => firmware.md5,
      reportProgress: (_file, bytes, total) => { progress.value = 100 * bytes / total; },
    });
    written = true;
    progress.value = 100;
    await loader.after("hard_reset");
    status.textContent = "Firmware verified. The gauge is restarting.";
  } catch (error) {
    if (written) {
      status.textContent = "Firmware verified. Reconnect USB or press RST to restart the gauge.";
    } else if (error.name === "NotFoundError") {
      status.textContent = "No USB serial port selected.";
    } else {
      status.textContent = error.message || "Flashing failed. Reconnect the display and try again.";
    }
  } finally {
    if (transport) {
      // The USB port can disappear as the gauge restarts.
      await transport.disconnect().catch(() => {});
    }
    setBusy(false);
  }
}

async function initialize() {
  if (location.protocol === "file:") return;
  if (!window.isSecureContext || !("serial" in navigator)) {
    status.textContent = "Open the installer over HTTPS or localhost in desktop Chrome or Edge.";
    return;
  }

  status.textContent = "Checking firmware…";
  let metadata;
  try {
    const response = await fetchFirmwareFile("images.json");
    metadata = await response.json();
  } catch {
    status.textContent = "Firmware files are missing or unreadable. Serve the extracted firmware ZIP or the generated preview folder and reload this page.";
    return;
  }
  if (!metadata?.install?.sha256 || !metadata?.update?.sha256) {
    status.textContent = "The firmware package is incomplete. Extract the full firmware ZIP or rebuild the preview, then reload this page.";
    return;
  }

  setBusy(false);
  status.textContent = "Choose Install or Update.";
  installButton.addEventListener("click", () => flash("install", metadata));
  updateButton.addEventListener("click", () => flash("update", metadata));
}

initialize();
