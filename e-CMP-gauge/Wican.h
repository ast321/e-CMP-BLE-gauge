#pragma once

#include <cmath>
#include <cstdint>

constexpr unsigned MaxAdapters = 6;

struct VehicleSample {
    float soc = NAN;
    float soh = NAN;
    float temperatureC = NAN;
    float energyKWh = NAN;
    float packCapacityKWh = NAN;
    float packVoltageV = NAN;
    float packCurrentA = NAN;
    float speedKmh = NAN;
    float powerKw = NAN;
    uint64_t motionTimeUs = 0;
};

enum class LinkState : uint8_t {
    SelectAdapter, Scanning, Searching, Connecting, Passkey, PairingFailed,
    Reading, Online, Waiting, Paused, Simulated, MissingTunnel, BadResponse, Unavailable
};

struct LinkView {
    LinkState state = LinkState::SelectAdapter;
    bool connected = false;
    VehicleSample sample;
    uint32_t revision = 0;
    unsigned adapterCount = 0;
    char adapters[MaxAdapters][24]{};
};

class Wican {
public:
    bool begin(const char* savedName);
    LinkView view() const;
    void scan();
    void select(const char* name);
    void forget();
    void pause(bool paused);
    void simulate(bool enabled);
    void enterPasskey(uint32_t passkey);
    void cancelPairing();
};
