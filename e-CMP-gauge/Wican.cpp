#include "Wican.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <NimBLEDevice.h>
#include <freertos/stream_buffer.h>
#include <algorithm>
#include <atomic>
#include <cstring>

namespace {
constexpr char requestBody[] = R"({"m":"GET","p":"/api/autopid"})";
constexpr uint32_t NoPasskey = UINT32_MAX;
constexpr size_t MaxBody = 24576;
constexpr unsigned FrameHeader = 8;
constexpr unsigned MaxFrame = 4096;
const NimBLEUUID serviceId(uint16_t(0xFFF0));
const NimBLEUUID responseId(uint16_t(0xFFF3));
const NimBLEUUID requestId(uint16_t(0xFFF4));

struct Settings {
    char name[24]{};
    bool paused = false;
    bool simulated = false;
    bool scan = false;
    bool forget = false;
    uint32_t revision = 0;
};

SemaphoreHandle_t lock = nullptr;
StreamBufferHandle_t incoming = nullptr;
Settings settings;
LinkView published;
std::atomic<uint32_t> passkey{NoPasskey};
std::atomic<bool> overflow{false};
std::atomic<bool> requestedPasskey{false};
std::atomic<int> authResult{0};
uint16_t sequence = 0;
uint8_t frame[MaxFrame + 1];
char body[MaxBody + 1];

Settings readSettings() {
    xSemaphoreTake(lock, portMAX_DELAY);
    const Settings result = settings;
    xSemaphoreGive(lock);
    return result;
}

bool current(const Settings& attempt) { return attempt.revision == readSettings().revision; }

void publish(LinkState state, const Settings& attempt, const VehicleSample& sample = {}, bool connected = false) {
    xSemaphoreTake(lock, portMAX_DELAY);
    if (attempt.revision == settings.revision) {
        published.state = state;
        published.connected = connected;
        published.sample = sample;
        ++published.revision;
    }
    xSemaphoreGive(lock);
}

class PairingCallbacks : public NimBLEClientCallbacks {
public:
    std::atomic<uint16_t> entryHandle{BLE_HS_CONN_HANDLE_NONE};

    void onPassKeyEntry(NimBLEConnInfo& info) override {
        entryHandle.store(info.getConnHandle());
        requestedPasskey.store(true);
    }

    void onConfirmPasskey(NimBLEConnInfo& info, uint32_t) override {
        NimBLEDevice::injectConfirmPasskey(info, false);
    }

    void onAuthenticationComplete(NimBLEConnInfo& info) override {
        authResult.store(info.isEncrypted() && info.isAuthenticated() ? 1 : -1);
    }
} pairing;

bool secure(NimBLEClient& client, const Settings& attempt) {
    authResult.store(0);
    requestedPasskey.store(false);
    passkey.store(NoPasskey);
    if (!client.secureConnection(true)) return false;
    const uint32_t started = millis();
    bool showedKeypad = false;
    while (current(attempt) && client.isConnected() && millis() - started < 45000) {
        const int result = authResult.load();
        if (result != 0) return result > 0;
        if (requestedPasskey.load()) {
            if (!showedKeypad) {
                publish(LinkState::Passkey, attempt, {}, true);
                showedKeypad = true;
            }
            const uint32_t entered = passkey.exchange(NoPasskey);
            if (entered != NoPasskey) {
                const NimBLEConnInfo info = client.getConnInfo();
                if (info.getConnHandle() != pairing.entryHandle.load() ||
                    !NimBLEDevice::injectPassKey(info, entered)) return false;
                requestedPasskey.store(false);
                publish(LinkState::Connecting, attempt, {}, true);
            }
        }
        delay(20);
    }
    return false;
}

void onIndication(NimBLERemoteCharacteristic*, uint8_t* data, size_t length, bool) {
    if (xStreamBufferSend(incoming, data, length, 0) != length) overflow.store(true);
}

uint16_t little16(const uint8_t* data) {
    return uint16_t(data[0]) | (uint16_t(data[1]) << 8);
}

bool receive(uint8_t* data, size_t size, NimBLEClient& client, const Settings& attempt,
             uint32_t started) {
    size_t read = 0;
    while (read < size && !overflow.load() && client.isConnected() && current(attempt) &&
           millis() - started < 4000) {
        read += xStreamBufferReceive(incoming, data + read, size - read, pdMS_TO_TICKS(40));
    }
    return read == size && !overflow.load();
}

bool requestAutoPid(NimBLEClient& client, NimBLERemoteCharacteristic& tx,
                    const Settings& attempt, size_t& bodyLength) {
    constexpr uint16_t length = sizeof(requestBody) - 1;
    if (++sequence == 0) ++sequence;
    uint8_t request[FrameHeader + length] = {
        0x57, 2, 1, 0, uint8_t(sequence), uint8_t(sequence >> 8), uint8_t(length), 0
    };
    memcpy(request + FrameHeader, requestBody, length);
    const size_t chunk = std::min<size_t>(490, client.getMTU() - 3);
    for (size_t offset = 0; offset < sizeof(request); offset += chunk) {
        if (!current(attempt) ||
            !tx.writeValue(request + offset, std::min(chunk, sizeof(request) - offset), true)) {
            return false;
        }
    }

    const uint32_t started = millis();
    bool haveHead = false;
    unsigned counter = 0;
    bodyLength = 0;
    while (millis() - started < 4000) {
        uint8_t header[FrameHeader];
        if (!receive(header, sizeof(header), client, attempt, started)) return false;
        const uint16_t size = little16(header + 6);
        if (header[0] != 0x57 || header[1] != 2 || little16(header + 4) != sequence ||
            size > MaxFrame || !receive(frame, size, client, attempt, started)) return false;
        if (header[2] == 3 && !haveHead) {
            JsonDocument head;
            if (deserializeJson(head, frame, size) || head["s"].as<int>() != 200) return false;
            haveHead = true;
            continue;
        }
        if (header[2] != 4 || !haveHead || header[3] >> 4 != (counter++ & 15) ||
            bodyLength + size > MaxBody) return false;
        memcpy(body + bodyLength, frame, size);
        bodyLength += size;
        if (header[3] & 1) {
            body[bodyLength] = '\0';
            return true;
        }
    }
    return false;
}

struct Reading {
    float value = NAN;
    uint64_t stamp = 0;
};

bool decodeAutoPid(size_t length, VehicleSample& sample) {
    JsonDocument filter;
    filter["stats"]["now_us"] = true;
    JsonObject row = filter["params"].to<JsonArray>().add<JsonObject>();
    row["name"] = true;
    row["unit"] = true;
    row["value"] = true;
    row["ts_us"] = true;
    JsonDocument result;
    if (deserializeJson(result, body, length, DeserializationOption::Filter(filter))) return false;
    const uint64_t now = result["stats"]["now_us"].as<uint64_t>();
    if (!now || !result["params"].is<JsonArray>()) return false;

    Reading speed, volts, amps;
    for (JsonObjectConst param : result["params"].as<JsonArrayConst>()) {
        const char* name = param["name"] | "";
        const char* unit = param["unit"] | "";
        const uint64_t stamp = param["ts_us"].as<uint64_t>();
        if (!stamp || stamp > now || now - stamp > 15000000 || !param["value"].is<float>()) continue;
        const float value = param["value"].as<float>();
        if (!std::isfinite(value)) continue;
        if (!strcmp(name, "SOC") && value >= 0 && value <= 100) sample.soc = value;
        if (!strcmp(name, "SOH") && value >= 0 && value <= 105) sample.soh = value;
        if (!strcmp(name, "PACK_TEMP_C") && value >= -45 && value <= 90) sample.temperatureC = value;
        if (!strcmp(name, "REMAINING_KWH") && value >= 0 && value <= 60) sample.energyKWh = value;
        if (!strcmp(name, "PACK_CAPACITY_KWH") && value > 0) sample.packCapacityKWh = value;
        if (!strcmp(name, "HV_V") && value >= 200 && value <= 500 && stamp >= volts.stamp) {
            volts = {value, stamp};
            sample.packVoltageV = value;
        }
        if (!strcmp(name, "HV_KWH_R") && !std::isfinite(sample.energyKWh)) {
            const float kWh = !strcmp(unit, "Wh") ? value / 1000.0f : value;
            if ((!strcmp(unit, "kWh") || !strcmp(unit, "Wh")) && kWh >= 0 && kWh <= 60) {
                sample.energyKWh = kWh;
            }
        }
        if (now - stamp > 3000000) continue;
        if ((!strcmp(name, "SPEED_KMH") || !strcmp(name, "VehicleSpeed")) &&
            value >= 0 && value <= 230 && stamp >= speed.stamp) speed = {value, stamp};
        if (!strcmp(name, "PACK_CURRENT_A") && fabsf(value) <= 550 && stamp >= amps.stamp) {
            amps = {value, stamp};
            sample.packCurrentA = value;
        }
    }
    if (speed.stamp && volts.stamp && now - volts.stamp <= 3000000 && amps.stamp) {
        const uint64_t oldest = std::min({speed.stamp, volts.stamp, amps.stamp});
        const uint64_t newest = std::max({speed.stamp, volts.stamp, amps.stamp});
        if (newest - oldest <= 1800000) {
            sample.speedKmh = speed.value;
            sample.powerKw = volts.value * amps.value / 1000.0f;
            sample.motionTimeUs = oldest;
        }
    }
    return true;
}

bool findAdapter(const Settings& attempt, bool list, NimBLEAddress& address) {
    NimBLEScan* scan = NimBLEDevice::getScan();
    scan->clearResults();
    if (!scan->start(list ? 3500 : 2400)) return false;
    while (scan->isScanning() && current(attempt)) delay(30);
    if (scan->isScanning()) scan->stop();
    if (!current(attempt)) return false;

    LinkView found;
    bool match = false;
    for (const auto* device : scan->getResults()) {
        if (!device->haveName()) continue;
        const auto name = device->getName();
        if (name.compare(0, 4, "WiC_") != 0 || name.size() >= sizeof(attempt.name)) continue;
        if (name == attempt.name) {
            address = device->getAddress();
            match = true;
        }
        bool duplicate = false;
        for (unsigned i = 0; i < found.adapterCount; ++i) {
            if (name == found.adapters[i]) duplicate = true;
        }
        if (!duplicate && found.adapterCount < MaxAdapters) {
            strcpy(found.adapters[found.adapterCount++], name.c_str());
        }
    }
    scan->clearResults();
    if (list) {
        xSemaphoreTake(lock, portMAX_DELAY);
        if (settings.revision == attempt.revision) {
            published.adapterCount = found.adapterCount;
            memcpy(published.adapters, found.adapters, sizeof(found.adapters));
            published.state = LinkState::SelectAdapter;
            ++published.revision;
        }
        xSemaphoreGive(lock);
    }
    return match;
}

LinkState runSession(NimBLEClient& client, const Settings& attempt, bool& received) {
    publish(LinkState::Connecting, attempt, {}, true);
    if (!secure(client, attempt)) return LinkState::PairingFailed;
    auto* service = client.getService(serviceId);
    auto* rx = service ? service->getCharacteristic(responseId) : nullptr;
    auto* tx = service ? service->getCharacteristic(requestId) : nullptr;
    xStreamBufferReset(incoming);
    overflow.store(false);
    if (!rx || !tx || !rx->canIndicate() || !tx->canWrite() || !rx->subscribe(false, onIndication)) {
        return LinkState::MissingTunnel;
    }
    publish(LinkState::Reading, attempt, {}, true);
    while (client.isConnected() && current(attempt)) {
        const uint32_t started = millis();
        VehicleSample sample;
        size_t length = 0;
        if (!requestAutoPid(client, *tx, attempt, length) || !decodeAutoPid(length, sample)) {
            return client.isConnected() ? LinkState::BadResponse : LinkState::Waiting;
        }
        received = true;
        publish(LinkState::Online, attempt, sample, true);
        while (millis() - started < 1000 && client.isConnected() && current(attempt)) delay(25);
    }
    return LinkState::Waiting;
}

void worker(void*) {
    if (!NimBLEDevice::init("e-CMP Gauge")) {
        publish(LinkState::Unavailable, readSettings());
        vTaskDelete(nullptr);
        return;
    }
    NimBLEDevice::setMTU(256);
    NimBLEDevice::setSecurityAuth(true, true, true);
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_KEYBOARD_ONLY);
    auto* scan = NimBLEDevice::getScan();
    scan->setActiveScan(true);
    scan->setInterval(90);
    scan->setWindow(60);
    scan->setMaxResults(60);
    auto* client = NimBLEDevice::createClient();
    if (!client) {
        publish(LinkState::Unavailable, readSettings());
        vTaskDelete(nullptr);
        return;
    }
    client->setClientCallbacks(&pairing, false);
    client->setConnectTimeout(5000);
    unsigned failures = 0;
    uint32_t lastRevision = UINT32_MAX;

    for (;;) {
        const Settings attempt = readSettings();
        if (attempt.revision != lastRevision) {
            lastRevision = attempt.revision;
            failures = 0;
        }
        if (attempt.forget) {
            NimBLEDevice::deleteAllBonds();
            xSemaphoreTake(lock, portMAX_DELAY);
            if (settings.revision == attempt.revision) settings.forget = false;
            xSemaphoreGive(lock);
        }
        if (attempt.simulated || attempt.paused || (!attempt.name[0] && !attempt.scan)) {
            publish(attempt.simulated ? LinkState::Simulated :
                    attempt.paused ? LinkState::Paused : LinkState::SelectAdapter, attempt);
            while (current(attempt)) delay(50);
            continue;
        }

        NimBLEAddress address;
        publish(attempt.scan ? LinkState::Scanning : LinkState::Searching, attempt);
        const bool found = findAdapter(attempt, attempt.scan, address);
        if (!current(attempt)) continue;
        if (attempt.scan) {
            while (current(attempt)) delay(50);
            continue;
        }

        LinkState state = LinkState::Waiting;
        bool received = false;
        if (found) {
            publish(LinkState::Connecting, attempt);
            if (client->connect(address) && current(attempt)) {
                state = runSession(*client, attempt, received);
            }
            if (client->isConnected()) client->disconnect();
            while (client->isConnected()) delay(25);
        }
        if (!current(attempt)) continue;
        publish(state, attempt);
        if (state == LinkState::PairingFailed || state == LinkState::MissingTunnel) {
            while (current(attempt)) delay(50);
            continue;
        }
        failures = received ? 0 : std::min(5u, failures + 1);
        const uint32_t start = millis();
        while (current(attempt) && millis() - start < (1000u << failures)) delay(50);
    }
}

void change(void (*edit)(Settings&)) {
    if (!lock) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    edit(settings);
    ++settings.revision;
    published.sample = {};
    published.connected = false;
    published.state = settings.simulated ? LinkState::Simulated :
                      settings.paused ? LinkState::Paused :
                      settings.scan ? LinkState::Scanning :
                      settings.name[0] ? LinkState::Searching : LinkState::SelectAdapter;
    ++published.revision;
    xSemaphoreGive(lock);
}
}  // namespace

bool Wican::begin(const char* savedName) {
    lock = xSemaphoreCreateMutex();
    incoming = xStreamBufferCreate(6144, 1);
    if (!lock || !incoming) return false;
    strlcpy(settings.name, savedName, sizeof(settings.name));
    return xTaskCreate(worker, "WiCAN", 8192, nullptr, 1, nullptr) == pdPASS;
}

LinkView Wican::view() const {
    if (!lock) { LinkView result; result.state = LinkState::Unavailable; return result; }
    xSemaphoreTake(lock, portMAX_DELAY);
    const LinkView result = published;
    xSemaphoreGive(lock);
    return result;
}

void Wican::scan() {
    change([](Settings& s) { s.scan = true; s.paused = false; published.adapterCount = 0; });
}

void Wican::select(const char* name) {
    if (!lock) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    strlcpy(settings.name, name, sizeof(settings.name));
    xSemaphoreGive(lock);
    change([](Settings& s) { s.scan = s.paused = false; });
}

void Wican::forget() {
    change([](Settings& s) { s.name[0] = 0; s.forget = true; s.scan = s.paused = false; });
}

void Wican::pause(bool paused) {
    change(paused ? +[](Settings& s) { s.paused = true; s.scan = false; }
                  : +[](Settings& s) { s.paused = false; s.scan = false; });
}

void Wican::simulate(bool enabled) {
    change(enabled ? +[](Settings& s) { s.simulated = true; s.scan = false; }
                   : +[](Settings& s) { s.simulated = s.scan = s.paused = false; });
}

void Wican::enterPasskey(uint32_t entered) { passkey.store(entered); }
void Wican::cancelPairing() { pause(true); }
