#include "../e-CMP-gauge/DriveHistory.h"

#include <cassert>
#include <cstdio>

namespace {
bool near(float actual, float expected) {
    return std::abs(actual - expected) < 0.001f;
}

void testRollingConsumption() {
    RollingConsumption rolling;
    MotionSample sample{1000000, 60, 12};
    auto advance = [&](uint32_t elapsedUs, float speedKmh, float powerKw) {
        const MotionSample next{sample.timeUs + elapsedUs, speedKmh, powerKw};
        rolling.add(sample, next, drivingInterval(sample, next));
        sample = next;
    };

    assert(std::isnan(rolling.average(5)));
    advance(1000000, 60, 12);
    assert(std::isnan(rolling.average(5)));
    assert(near(rolling.average(1), 20));
    for (int i = 0; i < 4; ++i) advance(1000000, 60, 12);
    assert(near(rolling.average(5), 20));

    // Clip an interval at the cutoff and weight by distance as speed changes.
    advance(1500000, 120, 0);
    assert(near(rolling.average(1), 100.0f * 6 / 90));
    assert(near(rolling.average(2), 100.0f * (12 * 0.5f + 6 * 1.5f) / (60 * 0.5f + 90 * 1.5f)));
    advance(1000000, 120, -24);
    advance(1000000, 120, -24);
    assert(near(rolling.average(1), -20));
    advance(1000000, 0, 0);
    assert(std::isnan(rolling.average(1)));
    advance(1000000, 60, 12);
    assert(std::isnan(rolling.average(1)));
    advance(1000000, 60, 12);
    assert(near(rolling.average(1), 20));

    advance(maxMotionGapUs + 1, 60, 12);
    assert(std::isnan(rolling.average(1)));
    for (int i = 0; i < 59; ++i) advance(1000000, 60, 12);
    assert(std::isnan(rolling.average(60)));
    for (int i = 0; i < 100; ++i) advance(1000000, 60, 12);
    assert(near(rolling.average(60), 20));
    assert(std::isnan(rolling.average(0)));
    assert(std::isnan(rolling.average(61)));
    rolling.reset();
    assert(std::isnan(rolling.average(1)));
}
}

int main() {
    DriveHistory history;
    for (int i = 0; i < 4; ++i) history.add(1, 0.2f);
    assert(std::isnan(recentConsumption(history.recent(50))));
    history.add(1, -0.1f);
    const auto provisional = history.recent(50);
    assert(near(provisional.km, 5));
    assert(near(recentConsumption(provisional), 14));
    assert(near(28 * 100 / recentConsumption(provisional), 200));

    history.add(0.5f, 0.25f);
    const auto partial = history.recent(1.25f);
    assert(near(partial.km, 1.25f));
    assert(near(partial.kWh, 0.175f));
    assert(near(history.recent(2).km, 2));
    assert(near(history.recent(2).kWh, 0.25f));

    const auto saved = history.checkpoint(11);
    assert(DriveHistory::valid(saved));
    DriveHistory restored;
    restored.restore(saved);
    auto interrupted = saved;
    interrupted.generation = 12;
    interrupted.bins[0].kWh = 0;
    assert(!DriveHistory::valid(interrupted));
    restored.restore(interrupted);
    assert(restored.generation() == 11);
    assert(near(restored.recent(50).km, 5.5f));
    assert(near(restored.recent(50).kWh, 0.95f));

    DriveHistory wrapped;
    for (int i = 0; i < 250; ++i) wrapped.add(1, 0.18f);
    wrapped.add(0.2f, 0.036f);
    assert(near(wrapped.recent(200).km, 200));
    assert(near(wrapped.recent(200).kWh, 36));
    assert(std::isnan(recentConsumption({5, 0})));
    assert(std::isnan(recentConsumption({5, -0.2f})));

    const MotionSample initial{1000000, 72, 36};
    const auto interval = drivingInterval(initial, {2000000, 72, -18});
    assert(near(interval.km, 0.02f));
    assert(near(interval.kWh, 0.0025f));
    assert(drivingInterval(initial, {5000000, 72, 36}).km == 0);
    assert(drivingInterval(initial, {1000000, 72, 36}).km == 0);
    assert(drivingInterval(initial, {2000000, 0, 36}).km == 0);
    testRollingConsumption();
    std::puts("Drive history tests passed");
}
