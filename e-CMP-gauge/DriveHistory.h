#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

class DriveHistory {
public:
    static constexpr unsigned capacity = 201;
    struct Bin {
        float km = 0;
        float kWh = 0;
    };
    struct Record {
        uint32_t version = 1;
        uint32_t generation = 0;
        uint32_t newest = 0;
        uint32_t count = 1;
        Bin bins[capacity]{};
        uint32_t checksum = 0;
    };

    void add(float km, float kWh) {
        if (!std::isfinite(km) || !std::isfinite(kWh) || km <= 0 || km > 1) return;
        const float kWhPerKm = kWh / km;
        while (km > 0) {
            if (data.bins[data.newest].km >= 1.0f) {
                data.newest = (data.newest + 1) % capacity;
                data.count = std::min(data.count + 1, uint32_t(capacity));
                data.bins[data.newest] = {};
            }
            Bin& bin = data.bins[data.newest];
            const float part = std::min(km, 1.0f - bin.km);
            bin.km += part;
            bin.kWh += part * kWhPerKm;
            km -= part;
        }
    }

    Bin recent(float windowKm) const {
        Bin result;
        for (unsigned offset = 0; offset < data.count && result.km < windowKm; ++offset) {
            const Bin& bin = data.bins[(data.newest + capacity - offset) % capacity];
            if (bin.km <= 0) continue;
            const float part = std::min(windowKm - result.km, bin.km);
            result.km += part;
            result.kWh += bin.kWh * part / bin.km;
        }
        return result;
    }

    const Record& checkpoint(uint32_t generation) {
        data.generation = generation;
        data.checksum = hash(data);
        return data;
    }

    static bool valid(const Record& record) {
        if (record.version != 1 || record.newest >= capacity || record.count == 0 ||
            record.count > capacity || record.checksum != hash(record)) return false;
        for (const Bin& bin : record.bins) {
            if (!std::isfinite(bin.km) || bin.km < 0 || bin.km > 1 ||
                !std::isfinite(bin.kWh)) return false;
        }
        return true;
    }

    void restore(const Record& record) { if (valid(record)) data = record; }
    uint32_t generation() const { return data.generation; }

private:
    static uint32_t hash(const Record& record) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(&record);
        uint32_t value = 2166136261u;
        for (unsigned i = 0; i < sizeof(Record) - sizeof(record.checksum); ++i) {
            value = (value ^ bytes[i]) * 16777619u;
        }
        return value;
    }

    Record data;
};

struct MotionSample {
    uint64_t timeUs = 0;
    float speedKmh = 0;
    float powerKw = 0;
};

constexpr uint32_t maxMotionGapUs = 3000000;
constexpr float minDrivingSpeedKmh = 1.0f;

inline DriveHistory::Bin drivingInterval(const MotionSample& before, const MotionSample& after) {
    if (!before.timeUs || after.timeUs <= before.timeUs ||
        after.timeUs - before.timeUs > maxMotionGapUs ||
        before.speedKmh < minDrivingSpeedKmh || after.speedKmh < minDrivingSpeedKmh) return {};
    const float hours = (after.timeUs - before.timeUs) / 3600000000.0f;
    return {(before.speedKmh + after.speedKmh) * 0.5f * hours,
            (before.powerKw + after.powerKw) * 0.5f * hours};
}

inline float recentConsumption(const DriveHistory::Bin& recent) {
    if (recent.km < 4.999f || recent.kWh <= 0) return NAN;
    return 100 * recent.kWh / recent.km;
}

class RollingConsumption {
public:
    static constexpr int defaultSeconds = 5;
    static constexpr int minSeconds = 1;
    static constexpr int maxSeconds = 60;

    void reset() { count = 0; }

    void add(const MotionSample& before, const MotionSample& after, DriveHistory::Bin driving) {
        if (!before.timeUs || after.timeUs <= before.timeUs ||
            after.timeUs - before.timeUs > maxMotionGapUs) {
            reset();
            return;
        }
        intervals[next] = {uint32_t(after.timeUs - before.timeUs), driving};
        next = (next + 1) % capacity;
        count = std::min(count + 1, capacity);
    }

    float average(int seconds) const {
        if (seconds < minSeconds || seconds > maxSeconds) return NAN;

        uint32_t remainingUs = uint32_t(seconds) * 1000000;
        DriveHistory::Bin total;
        for (unsigned offset = 0; offset < count && remainingUs; ++offset) {
            const auto& interval = intervals[(next + capacity - 1 - offset) % capacity];
            const uint32_t usedUs = std::min(remainingUs, interval.durationUs);
            const float fraction = float(usedUs) / interval.durationUs;
            total.km += interval.driving.km * fraction;
            total.kWh += interval.driving.kWh * fraction;
            remainingUs -= usedUs;
        }
        if (remainingUs || total.km <= 0) return NAN;
        return 100 * total.kWh / total.km;
    }

private:
    // Keep at least a minute of samples at the configured 1 Hz rate, with room for jitter.
    static constexpr unsigned capacity = 128;
    struct Interval {
        uint32_t durationUs;
        DriveHistory::Bin driving;
    };
    Interval intervals[capacity]{};
    unsigned next = 0;
    unsigned count = 0;
};
