#include "Board.h"
#include "DriveHistory.h"
#include "GaugeFontData.h"
#include "Wican.h"

#include <Preferences.h>
#include <array>
#include <cstring>

namespace {
RoundDisplay display;
RoundTouch touch;
lgfx::LGFX_Sprite sprite(&display);
lgfx::LGFXBase* canvas = &display;
Preferences store;
Wican wican;
DriveHistory history;
RollingConsumption rollingConsumption;
MotionSample previousMotion;
LinkView linkView;
char adapter[24]{};
bool hasStore = false;
bool bleReady = false;
bool simulated = false;
bool paused = false;
bool dirty = true;
constexpr int minBrightness = 8;
constexpr int maxBrightness = 255;
constexpr uint8_t defaultBrightness = 160;
uint8_t brightness = defaultBrightness;
bool brightnessChanged = false;
uint32_t brightnessChangedAt = 0;
uint8_t screenRotation = 0;
unsigned windowKm = 50;
int consumptionSeconds = RollingConsumption::defaultSeconds;
unsigned page = 0;
unsigned listStart = 0;
uint32_t demoStart = 0;
uint32_t lastDraw = 0;
uint32_t lastTelemetry = 0;
uint32_t lastSave = 0;
float unsavedKm = 0;
enum class Screen {
    Gauge, Setup, GaugePages, Rotation, Bluetooth, Adapters, Window, ConsumptionWindow, Passkey, Forget, ResetDrive
};
Screen screen = Screen::Gauge;
bool resetDriveFailed = false;
int setupScroll = 0;
bool showSoh = false;
int gaugePagesScroll = 0;
bool lastGaugeWarning = false;
char digits[7]{};
unsigned digitCount = 0;

constexpr uint16_t background = 0x0842;
constexpr uint16_t face = 0x0000;
constexpr uint16_t card = 0x1927;
constexpr uint16_t white = 0xF79F;
constexpr uint16_t muted = 0x9D36;
constexpr uint16_t teal = 0x3F98;
constexpr uint16_t blue = 0x6E7F;
constexpr uint16_t amber = 0xFDCB;
constexpr int cx = 120;
constexpr int cy = 120;
constexpr int valueWidth = 164;
constexpr int valueHeight = 62;
constexpr int menuWidth = 200;

lgfx::PointerWrapper labelData(GaugeFontData::labelVlw, sizeof(GaugeFontData::labelVlw));
lgfx::PointerWrapper valueData(GaugeFontData::valueVlw, sizeof(GaugeFontData::valueVlw));
lgfx::PointerWrapper textData(GaugeFontData::textVlw, sizeof(GaugeFontData::textVlw));
lgfx::VLWfont smoothLabel;
lgfx::VLWfont smoothValue;
lgfx::VLWfont smoothText;
const lgfx::IFont* labelFont = &lgfx::fonts::FreeSansBold12pt7b;
const lgfx::IFont* valueFont = &lgfx::fonts::FreeSansBold24pt7b;
const lgfx::IFont* textFont = &lgfx::fonts::Font2;

struct Gauge {
    const char* label;
    const char* unit;
    uint16_t accent;
    float lower;
    float upper;
    unsigned precision;
};
constexpr Gauge gauges[] = {
    {"SOC", "%", teal, 0, 100, 1},
    {"RANGE", "km", blue, 0, 400, 0},
    {"CONS", "kWh / 100 km", teal, -50, 100, 1},
    {"AVG CONS", "kWh / 100 km", teal, 0, 40, 1},
    {"KWH", "kWh", teal, 0, 50, 1},
    {"BATT TEMP", "°C", amber, -30, 50, 0},
    {"HV VOLT", "V", blue, 300, 450, 0},
    {"HV CURR", "A", blue, -100, 300, 0}
};
constexpr unsigned pageCount = sizeof(gauges) / sizeof(gauges[0]);
constexpr unsigned rangePage = 1;
constexpr unsigned instantConsumptionPage = 2;
constexpr unsigned averageConsumptionPage = 3;
constexpr unsigned energyPage = 4;
constexpr unsigned currentPage = 7;
constexpr uint8_t allGaugePages = (1u << pageCount) - 1;
struct PageSettings {
    uint8_t visible = allGaugePages;
    std::array<uint8_t, pageCount> order{};

    PageSettings() {
        for (unsigned i = 0; i < order.size(); ++i) order[i] = i;
    }

    bool valid() const {
        if (!visible || (visible & ~allGaugePages)) return false;
        unsigned seen = 0;
        for (auto index : order) {
            if (index >= pageCount || (seen & (1u << index))) return false;
            seen |= 1u << index;
        }
        return true;
    }
};
PageSettings gaugePages;

struct PageDrag {
    unsigned from = pageCount;
    unsigned to = pageCount;
    int fingerY = 0;
    int grabOffset = 0;
    uint32_t lastScroll = 0;
    bool moved = false;

    bool active() const { return from < pageCount; }
};
PageDrag pageDrag;

bool gaugeVisible(unsigned index) { return gaugePages.visible & (1u << index); }

unsigned firstVisibleGauge() {
    for (auto index : gaugePages.order) {
        if (gaugeVisible(index)) return index;
    }
    return 0;
}

unsigned nextVisibleGauge(unsigned current, int direction) {
    const auto& order = gaugePages.order;
    unsigned position = std::find(order.begin(), order.end(), current) - order.begin();
    if (position == pageCount) return firstVisibleGauge();
    do {
        position = (int(position) + direction + int(pageCount)) % int(pageCount);
    } while (!gaugeVisible(order[position]));
    return order[position];
}

constexpr int menuListTop = 50;
constexpr int menuListHeight = 138;
constexpr int menuListBottom = menuListTop + menuListHeight;
constexpr int menuRowSpacing = 52;
constexpr int menuRowY(unsigned row) { return menuListTop + 23 + menuRowSpacing * int(row); }
constexpr int menuRowWidth = 184;
constexpr int menuRowHeight = 36;
constexpr int gaugeHandleOffset = 65;
constexpr int gaugeHandleWidth = 42;
constexpr int gaugeCheckOffset = 65;
constexpr int menuFooterY = 210;
constexpr int menuFooterWidth = 88;
constexpr int menuFooterHeight = 28;
constexpr const char* rotationLabels[] = {"0°", "90°", "180°", "270°"};
constexpr unsigned rotationCount = sizeof(rotationLabels) / sizeof(rotationLabels[0]);
constexpr int rotationButtonX(unsigned index) { return 73 + 94 * int(index % 2); }
constexpr int rotationButtonY(unsigned index) { return 81 + 57 * int(index / 2); }
constexpr int rotationButtonWidth = 80;
constexpr int rotationButtonHeight = 40;
constexpr int rotationBackY = 194;

struct GaugeFrame {
    unsigned page = 0;
    float fill = 0.0f;
    char value[18]{};
    char detail[32]{};
    char progress[20]{};
    uint16_t detailColor = muted;
    bool connected = false;
};

struct GaugeSlide {
    GaugeFrame from;
    GaugeFrame to;
    uint32_t started = 0;
    int direction = 0;
    int queuedDirection = 0;
};

GaugeSlide slide;
constexpr uint32_t slideDuration = 260;
constexpr uint32_t slideFrameInterval = 20;

enum class GaugeBandKind { Heading, Value, Unit, Detail, Progress };

struct GaugeBand {
    GaugeBandKind kind;
    int top;
    int width;
    int height;
};

constexpr GaugeBand gaugeBands[] = {
    {GaugeBandKind::Heading, 60, 132, 21},
    {GaugeBandKind::Value, 82, valueWidth, valueHeight},
    {GaugeBandKind::Unit, 145, 146, 19},
    {GaugeBandKind::Detail, 168, 128, 21},
    {GaugeBandKind::Progress, 189, 84, 15},
};

void textAt(const char* label, int x, int y, const lgfx::IFont* font, uint16_t color,
            uint16_t surface = background, int maxWidth = 0) {
    canvas->setFont(font);
    if (maxWidth > 0) {
        const int width = canvas->textWidth(label);
        if (width > maxWidth) canvas->setTextSize(float(maxWidth) / width, 1.0f);
    }
    canvas->setTextColor(color, surface);
    canvas->setTextDatum(lgfx::textdatum_t::middle_center);
    canvas->drawString(label, x, y);
    canvas->setTextSize(1.0f);
}

void small(const char* label, int x, int y, uint16_t color = muted) {
    textAt(label, x, y, textFont, color, background, 166);
}

void button(const char* label, int x, int y, int width, int height, uint16_t color = white) {
    canvas->fillSmoothRoundRect(x - width / 2, y - height / 2, width, height, 8, card);
    textAt(label, x, y, textFont, color, card, width - 12);
}

void backButton(int y, int width, int height) {
    canvas->fillSmoothRoundRect(cx - width / 2, y - height / 2, width, height, 8, card);
    canvas->drawWideLine(cx - 8, y, cx + 9, y, 1.25f, white);
    canvas->drawWideLine(cx - 8, y, cx - 1, y - 7, 1.25f, white);
    canvas->drawWideLine(cx - 8, y, cx - 1, y + 7, 1.25f, white);
}

bool hit(const TouchEvent& event, int x, int y, int width, int height) {
    return abs(event.x - x) <= width / 2 && abs(event.y - y) <= height / 2;
}

const char* statusLabel(LinkState state) {
    switch (state) {
        case LinkState::SelectAdapter: return "Select WiCAN in setup";
        case LinkState::Scanning: return "Scanning for WiCAN";
        case LinkState::Searching: return "Looking for WiCAN";
        case LinkState::Connecting: return "Connecting";
        case LinkState::Passkey: return "Enter BLE passcode";
        case LinkState::PairingFailed: return "Pairing failed";
        case LinkState::Reading: return "Reading AutoPID";
        case LinkState::Online: return "WiCAN connected";
        case LinkState::Waiting: return "WiCAN out of reach";
        case LinkState::Paused: return "BLE paused";
        case LinkState::Simulated: return "SIMULATED";
        case LinkState::MissingTunnel: return "BLE HTTP unavailable";
        case LinkState::BadResponse: return "AutoPID response error";
        case LinkState::Unavailable: return "BLE unavailable";
    }
    return "";
}

void restoreHistory() {
    if (!hasStore) return;
    DriveHistory::Record best;
    DriveHistory::Record candidate;
    for (const char* slot : {"trip0", "trip1"}) {
        if (store.getBytesLength(slot) != sizeof(candidate) ||
            store.getBytes(slot, &candidate, sizeof(candidate)) != sizeof(candidate) ||
            !DriveHistory::valid(candidate)) continue;
        if (candidate.generation > best.generation) best = candidate;
    }
    history.restore(best);
}

const char* historySlot(uint32_t generation) { return generation & 1 ? "trip1" : "trip0"; }

void saveHistory() {
    if (!hasStore || unsavedKm <= 0) return;
    lastSave = millis();
    const uint32_t generation = history.generation() + 1;
    const auto& record = history.checkpoint(generation);
    if (store.putBytes(historySlot(generation), &record, sizeof(record)) == sizeof(record)) {
        unsavedKm = 0;
    } else {
        // Keep the older slot selected for the next successful checkpoint.
        history.checkpoint(generation - 1);
        Serial.println("Drive history save failed");
    }
}

bool resetDriveData() {
    if (!hasStore) return false;
    const uint32_t previousGeneration = history.generation();
    const uint32_t generation = previousGeneration + 1;
    DriveHistory empty;
    const auto& record = empty.checkpoint(generation);
    // Keep the old history recoverable until the empty checkpoint has been committed.
    if (store.putBytes(historySlot(generation), &record, sizeof(record)) != sizeof(record)) return false;
    if (store.isKey(historySlot(previousGeneration))) store.remove(historySlot(previousGeneration));
    history = empty;
    previousMotion = {};
    rollingConsumption.reset();
    unsavedKm = 0;
    lastSave = millis();
    return true;
}

void recordMotion(const LinkView& latest) {
    if (simulated || latest.state != LinkState::Online || !latest.sample.motionTimeUs) {
        if (previousMotion.timeUs && !simulated) saveHistory();
        previousMotion = {};
        rollingConsumption.reset();
        return;
    }
    const auto& reading = latest.sample;
    if (reading.motionTimeUs == previousMotion.timeUs) return;
    const MotionSample next{reading.motionTimeUs, reading.speedKmh, reading.powerKw};
    const auto delta = drivingInterval(previousMotion, next);
    rollingConsumption.add(previousMotion, next, delta);
    history.add(delta.km, delta.kWh);
    unsavedKm += delta.km;
    previousMotion = next;
}

VehicleSample demoSample() {
    const float phase = ((millis() - demoStart) % 32000) / 32000.0f * 6.2831853f;
    VehicleSample sample;
    sample.soc = 68 + 21 * sinf(phase);
    sample.temperatureC = 24 + 14 * sinf(phase + 0.9f);
    sample.energyKWh = 0.445f * sample.soc;
    sample.packVoltageV = 335 + 0.72f * sample.soc;
    sample.packCurrentA = 140 + 320 * sinf(phase + 2.0f);
    return sample;
}

float demoInstantConsumption() {
    constexpr uint32_t periodMs = 18000;
    constexpr float cycle = 6.2831853f;
    const float phase = ((millis() - demoStart) % periodMs) * cycle / periodMs;
    const float span = consumptionSeconds * 1000 * cycle / periodMs;
    // Average the demo's sinusoidal consumption over the selected time window.
    return 19 + 10 * (sinf(phase) - sinf(phase - span)) / span;
}

uint16_t blend565Alpha(uint16_t base, uint16_t top, unsigned alpha) {
    const unsigned inverse = 256 - alpha;
    const unsigned red = ((base >> 11) * inverse + (top >> 11) * alpha + 128) >> 8;
    const unsigned green = (((base >> 5) & 63) * inverse + ((top >> 5) & 63) * alpha + 128) >> 8;
    const unsigned blue = ((base & 31) * inverse + (top & 31) * alpha + 128) >> 8;
    return uint16_t((red << 11) | (green << 5) | blue);
}

uint16_t blend565(uint16_t base, uint16_t top, float coverage) {
    return blend565Alpha(base, top, lroundf(coverage * 256));
}

struct GaugeArc {
    int endX;
    int endY;
    bool wide;

    explicit GaugeArc(float fraction)
        : endX(lroundf(256 * cosf((135 + 270 * fraction) * DEG_TO_RAD))),
          endY(lroundf(256 * sinf((135 + 270 * fraction) * DEG_TO_RAD))),
          wide(fraction > 2.0f / 3.0f) {}

    int coverage(int x, int y, int radialAlpha) const {
        // Signed distances to the end rays, in 1/256-pixel units.
        const int fromStart = -181 * (x + y);
        const int fromEnd = x * endY - y * endX;
        const int angleMargin = wide ? std::max(fromStart, fromEnd) : std::min(fromStart, fromEnd);
        return std::max(0, std::min(radialAlpha, angleMargin + 128));
    }
};

constexpr int gaugeArcOuterRadius = 118;
constexpr int gaugeArcInnerRadius = gaugeArcOuterRadius - 10;
constexpr int gaugeFaceRadius = gaugeArcInnerRadius - 3;

void drawGaugeArc(float fraction, uint16_t accent) {
    constexpr int outer = gaugeArcOuterRadius;
    constexpr int inner = gaugeArcInnerRadius;
    // The ends of the 270-degree arc are on the lower diagonals.
    constexpr int bottom = (outer * 181 + 255) / 256;
    // At these radii a linear blend in squared distance approximates a
    // one-pixel radial edge without a software square root for each pixel.
    constexpr int innerEdge = inner * inner - inner;
    constexpr int outerEdge = outer * outer + outer;
    struct Span { uint8_t left; uint8_t right; };
    static Span spans[outer + bottom + 1]{};
    static bool spansReady = false;
    if (!spansReady) {
        for (int y = -outer; y <= bottom; ++y) {
            const int right = sqrtf(std::max(0, outerEdge - y * y));
            const int left = sqrtf(std::max(0, innerEdge - y * y));
            spans[y + outer] = {uint8_t(std::max(left, y - 1)), uint8_t(right)};
        }
        spansReady = true;
    }

    static const GaugeArc track(1.0f);
    const GaugeArc progress(fraction);
    lgfx::rgb565_t row[outer * 2 + 1];
    for (int y = -outer; y <= bottom; ++y) {
        const Span span = spans[y + outer];
        if (span.left > span.right) continue;
        const auto paint = [&](int first, int last) {
            for (int x = first; x <= last; ++x) {
                const int radiusSquared = x * x + y * y;
                const int innerAlpha = (radiusSquared - innerEdge) * 256 / (2 * inner);
                const int outerAlpha = (outerEdge - radiusSquared) * 256 / (2 * outer);
                const int radialAlpha = std::min(256, std::min(innerAlpha, outerAlpha));
                const int trackAlpha = track.coverage(x, y, radialAlpha);
                const int fillAlpha = fraction > 0 ? progress.coverage(x, y, trackAlpha) : 0;
                if (fillAlpha == trackAlpha) {
                    row[x - first] = blend565Alpha(background, accent, trackAlpha);
                } else {
                    const auto trackColor = blend565Alpha(background, card, trackAlpha);
                    row[x - first] = fillAlpha ? blend565Alpha(trackColor, accent, fillAlpha) : trackColor;
                }
            }
            canvas->pushImage(cx + first, cy + y, last - first + 1, 1, row);
        };
        if (span.left == 0) paint(-span.right, span.right);
        else {
            paint(-span.right, -span.left);
            paint(span.left, span.right);
        }
    }
}

template <int radius>
void drawDisc(int centerX, int centerY, uint16_t under, uint16_t color) {
    lgfx::rgb565_t row[2 * radius + 1];
    for (int y = -radius; y <= radius; ++y) {
        const int right = sqrtf((radius + 0.5f) * (radius + 0.5f) - y * y);
        for (int x = -right; x <= right; ++x) {
            const float distance = sqrtf(x * x + y * y);
            const float alpha = std::min(1.0f, radius + 0.5f - distance);
            row[x + right] = blend565(under, color, alpha);
        }
        display.pushImage(centerX - right, centerY + y, right * 2 + 1, 1, row);
    }
}

void drawGaugeFace() {
    constexpr uint16_t outline = 0x2167;
    drawDisc<gaugeFaceRadius>(cx, cy, background, outline);
    drawDisc<gaugeFaceRadius - 2>(cx, cy, outline, face);
    for (int tick = 0; tick <= 12; ++tick) {
        const float angle = (135 + tick * 22.5f) * DEG_TO_RAD;
        const int ax = lroundf((gaugeFaceRadius - 3) * cosf(angle));
        const int ay = lroundf((gaugeFaceRadius - 3) * sinf(angle));
        const int bx = lroundf((gaugeFaceRadius - 6) * cosf(angle));
        const int by = lroundf((gaugeFaceRadius - 6) * sinf(angle));
        display.drawLine(cx + ax, cy + ay, cx + bx, cy + by, uint16_t(0x4209));
    }
}

void drawGaugeDots(unsigned selected, bool newFace = false) {
    static unsigned drawnPage = pageCount;
    static uint8_t drawnVisibility = 0;
    if (!newFace && drawnPage == selected && drawnVisibility == gaugePages.visible) return;

    constexpr int y = 229;
    constexpr int spacing = 11;
    constexpr int maxRadius = 3;
    constexpr int width = int(pageCount - 1) * spacing + 2 * maxRadius + 3;
    constexpr int height = 2 * maxRadius + 1;
    lgfx::rgb565_t pixels[width * height];
    std::fill_n(pixels, width * height, lgfx::rgb565_t(background));

    unsigned visibleCount = 0;
    for (auto i : gaugePages.order) visibleCount += gaugeVisible(i);
    unsigned position = 0;
    for (auto i : gaugePages.order) {
        if (!gaugeVisible(i)) continue;
        const bool active = i == selected;
        const int x = width / 2 + int(position++) * spacing - int(visibleCount - 1) * spacing / 2;
        const int radius = active ? maxRadius : 2;
        const uint16_t color = active ? gauges[i].accent : muted;
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                const float coverage = std::clamp(radius + 0.5f - sqrtf(dx * dx + dy * dy), 0.0f, 1.0f);
                pixels[(dy + maxRadius) * width + x + dx] = blend565(background, color, coverage);
            }
        }
    }
    // Send the completed strip together so a dot is never cleared in a separate write.
    display.pushImage(cx - width / 2, y - maxRadius, width, height, pixels);
    drawnPage = selected;
    drawnVisibility = gaugePages.visible;
}

GaugeFrame gaugeFrame(unsigned index) {
    const Gauge& gauge = gauges[index];
    const auto sample = simulated ? demoSample() : linkView.sample;
    auto recent = history.recent(windowKm);
    if (simulated) {
        const float consumption = 17 + 3.5f * cosf(((millis() - demoStart) % 21000) / 3342.25f);
        recent = {float(windowKm), windowKm * consumption / 100};
    }
    const float consumption = recentConsumption(recent);
    const bool liveRangeInputs = simulated || sample.motionTimeUs;
    const bool liveInstantInputs = linkView.state == LinkState::Online &&
        sample.motionTimeUs && sample.speedKmh >= minDrivingSpeedKmh;
    const float instant = simulated ? demoInstantConsumption() :
        (liveInstantInputs ? rollingConsumption.average(consumptionSeconds) : NAN);
    const float range = std::isfinite(sample.energyKWh) && std::isfinite(consumption)
                        ? sample.energyKWh * 100.0f / consumption : NAN;
    const float values[] = {sample.soc, range, instant, liveRangeInputs ? consumption : NAN,
                            sample.energyKWh, sample.temperatureC, sample.packVoltageV, sample.packCurrentA};
    const float value = values[index];
    const float upper = index == energyPage && std::isfinite(sample.packCapacityKWh)
        ? sample.packCapacityKWh : gauge.upper;

    GaugeFrame result;
    result.page = index;
    result.connected = !simulated && linkView.connected;
    result.fill = std::isfinite(value)
        ? std::clamp((value - gauge.lower) / (upper - gauge.lower), 0.0f, 1.0f) : 0;
    if (std::isfinite(value)) {
        if (value >= 9999) strlcpy(result.value, "9999+", sizeof(result.value));
        else snprintf(result.value, sizeof(result.value), "%.*f", int(gauge.precision), double(value));
    }
    if (simulated) {
        strlcpy(result.detail, "SIMULATED", sizeof(result.detail));
        result.detailColor = amber;
    } else if (!result.connected) {
        strlcpy(result.detail, statusLabel(linkView.state), sizeof(result.detail));
    } else if (std::isfinite(value)) {
        strlcpy(result.detail, "Live", sizeof(result.detail));
        result.detailColor = teal;
    } else {
        const bool waitingForHistory = (index == instantConsumptionPage && liveInstantInputs) ||
            (liveRangeInputs && (index == averageConsumptionPage ||
             (index == rangePage && std::isfinite(sample.energyKWh))));
        strlcpy(result.detail, waitingForHistory ? "Needs more data" : "No data", sizeof(result.detail));
        result.detailColor = waitingForHistory ? amber : muted;
    }
    if (index == instantConsumptionPage) {
        snprintf(result.progress, sizeof(result.progress), "%d s avg", consumptionSeconds);
    } else if (result.connected && (index == rangePage || index == averageConsumptionPage) &&
        (recent.km > 0 || !strcmp(result.detail, "Needs more data")) && recent.km + 0.001f < windowKm) {
        snprintf(result.progress, sizeof(result.progress), "%.1f/%u km", double(recent.km), windowKm);
    }
    return result;
}

void drawBandText(const GaugeBand& band, const GaugeFrame& frame, int x, int y) {
    const Gauge& gauge = gauges[frame.page];
    switch (band.kind) {
        case GaugeBandKind::Heading:
            textAt(gauge.label, x, y, labelFont, gauge.accent, face, band.width);
            break;
        case GaugeBandKind::Value:
            if (frame.value[0]) textAt(frame.value, x, y, valueFont, white, face, band.width);
            else canvas->fillSmoothRoundRect(x - 18, y - 2, 36, 5, 2, muted);
            break;
        case GaugeBandKind::Unit:
            textAt(gauge.unit, x, y, textFont, white, face, band.width);
            break;
        case GaugeBandKind::Detail: {
            int textX = x;
            int width = band.width - 2;
            if (frame.connected) {
                constexpr int slot = 15;
                width -= slot;
                canvas->setFont(textFont);
                const int textWidth = std::min<int>(width, canvas->textWidth(frame.detail));
                const int icon = x - (textWidth + slot) / 2 + 5;
                canvas->drawLine(icon, y - 6, icon, y + 6, teal);
                canvas->drawLine(icon, y - 6, icon + 4, y - 2, teal);
                canvas->drawLine(icon + 4, y - 2, icon - 4, y + 4, teal);
                canvas->drawLine(icon, y + 6, icon + 4, y + 2, teal);
                canvas->drawLine(icon + 4, y + 2, icon - 4, y - 4, teal);
                textX += slot / 2;
            }
            textAt(frame.detail, textX, y, textFont, frame.detailColor, face, width);
            break;
        }
        case GaugeBandKind::Progress:
            if (frame.progress[0]) textAt(frame.progress, x, y, textFont, muted, face, band.width - 2);
            break;
    }
}

void drawGaugeBand(const GaugeBand& band, const GaugeFrame& current, const GaugeFrame* incoming,
                   int outgoingX, int incomingX) {
    const int left = cx - band.width / 2;
    const bool buffered = sprite.getBuffer();
    const int x = buffered ? 0 : left;
    const int y = buffered ? 0 : band.top;
    const int middleX = x + band.width / 2;
    const int middleY = y + band.height / 2;

    if (buffered) canvas = &sprite;
    canvas->setClipRect(x, y, band.width, band.height);
    canvas->fillRect(x, y, band.width, band.height, face);
    if (abs(outgoingX) < band.width) drawBandText(band, current, middleX + outgoingX, middleY);
    if (incoming && abs(incomingX) < band.width) drawBandText(band, *incoming, middleX + incomingX, middleY);
    canvas->clearClipRect();
    if (buffered) {
        canvas = &display;
        display.setClipRect(left, band.top, band.width, band.height);
        sprite.pushSprite(left, band.top);
        display.waitDMA();
        display.clearClipRect();
    }
}

void drawGauge(bool newFace) {
    const auto frame = gaugeFrame(page);
    if (newFace) drawGaugeFace();
    drawGaugeArc(frame.fill, gauges[page].accent);
    for (const auto& band : gaugeBands) drawGaugeBand(band, frame, nullptr, 0, 0);
    drawGaugeDots(page, newFace);
}

void beginSlide(int direction) {
    const unsigned target = nextVisibleGauge(page, direction);
    if (target == page) return;
    if (!sprite.getBuffer()) {
        page = target;
        dirty = true;
        return;
    }
    if (slide.direction) {
        slide.queuedDirection = direction;
        return;
    }
    slide.from = gaugeFrame(page);
    slide.to = gaugeFrame(target);
    slide.direction = direction;
    slide.started = millis();
    dirty = true;
}

void drawSlide(uint32_t now) {
    const float time = std::min(1.0f, (now - slide.started) / float(slideDuration));
    const float eased = time * time * (3.0f - 2.0f * time);
    constexpr int travel = valueWidth + 8;
    const int distance = lroundf(travel * eased);
    const int outgoingX = -slide.direction * distance;
    const int incomingX = slide.direction * (travel - distance);
    const float fill = slide.from.fill + (slide.to.fill - slide.from.fill) * eased;
    const uint16_t accent = blend565(gauges[slide.from.page].accent, gauges[slide.to.page].accent, eased);
    drawGaugeArc(fill, accent);
    for (const auto& band : gaugeBands) drawGaugeBand(band, slide.from, &slide.to, outgoingX, incomingX);
    drawGaugeDots(eased < 0.5f ? slide.from.page : slide.to.page);
}

const char* adapterLabel() { return adapter[0] ? adapter : "No adapter selected"; }

enum class SetupAction { Open, Simulation, ShowSoh };

struct SetupOption {
    const char* label;
    Screen target = Screen::Setup;
    SetupAction action = SetupAction::Open;
};
constexpr SetupOption setupOptions[] = {
    {"Bluetooth", Screen::Bluetooth},
    {"Simulated data", Screen::Setup, SetupAction::Simulation},
    {"Gauge pages", Screen::GaugePages},
    {"Rotation", Screen::Rotation},
    {"Range window", Screen::Window},
    {"Consumption window", Screen::ConsumptionWindow},
    {"Battery SOH", Screen::Setup, SetupAction::ShowSoh},
    {"Reset drive data", Screen::ResetDrive}
};

bool isScrollMenu() {
    return screen == Screen::Setup || screen == Screen::GaugePages;
}

int& menuScroll() {
    return screen == Screen::Setup ? setupScroll : gaugePagesScroll;
}

unsigned menuRowCount() {
    return screen == Screen::Setup ? sizeof(setupOptions) / sizeof(setupOptions[0]) : pageCount + 1;
}

int menuMaxScroll(unsigned rows) {
    return menuRowY(rows - 1) + menuRowHeight / 2 + 5 - menuListBottom;
}

unsigned previewGaugeOrder(unsigned row) {
    if (row == pageDrag.to) return gaugePages.order[pageDrag.from];
    if (pageDrag.from <= row && row < pageDrag.to) ++row;
    else if (pageDrag.to < row && row <= pageDrag.from) --row;
    return gaugePages.order[row];
}

void drawGaugePageRow(unsigned index, int x, int y, bool dragging = false) {
    const uint16_t surface = dragging ? 0x214A : card;
    const bool visible = gaugeVisible(index);
    canvas->fillSmoothRoundRect(x - menuRowWidth / 2, y - menuRowHeight / 2,
                                menuRowWidth, menuRowHeight, 8, surface);
    const int handle = x - gaugeHandleOffset;
    canvas->fillRoundRect(handle - 9, y - 5, 19, 3, 1, dragging ? teal : muted);
    canvas->fillRoundRect(handle - 9, y + 3, 19, 3, 1, dragging ? teal : muted);
    textAt(gauges[index].label, x, y, textFont, white, surface, 100);

    const int checkX = x + gaugeCheckOffset;
    canvas->drawRoundRect(checkX - 9, y - 9, 19, 19, 3, visible ? teal : muted);
    if (visible) {
        canvas->drawWideLine(checkX - 5, y, checkX - 1, y + 4, 1.15f, teal);
        canvas->drawWideLine(checkX - 1, y + 4, checkX + 6, y - 4, 1.15f, teal);
    }
}

void drawMenuRow(unsigned row, int x, int y) {
    if (screen == Screen::Setup) {
        const auto& option = setupOptions[row];
        if (option.action == SetupAction::Simulation) {
            button(simulated ? "Simulated data  ON" : "Simulated data  OFF", x, y,
                   menuRowWidth, menuRowHeight, simulated ? amber : white);
        } else if (option.action == SetupAction::ShowSoh && showSoh) {
            const float soh = simulated ? 96.4f : linkView.sample.soh;
            char label[32];
            uint16_t color = muted;
            if (std::isfinite(soh)) {
                snprintf(label, sizeof(label), "SOH  %.1f%%%s", double(soh), simulated ? "  (sim)" : "");
                color = simulated ? amber : white;
            } else {
                strlcpy(label, "SOH  No data", sizeof(label));
            }
            button(label, x, y, menuRowWidth, menuRowHeight, color);
        } else {
            button(option.label, x, y, menuRowWidth, menuRowHeight);
        }
    } else if (row == pageCount) {
        button("Restore defaults", x, y, menuRowWidth, menuRowHeight);
    } else if (row != pageDrag.to) {
        drawGaugePageRow(previewGaugeOrder(row), x, y);
    }
}

void drawScrollMenu() {
    display.fillRect(cx - 88, 18, 176, 24, background);
    if (screen == Screen::GaugePages && lastGaugeWarning) {
        small("Keep one gauge on", cx, 30, amber);
    } else {
        small(screen == Screen::Setup ? "SETUP" : "GAUGE PAGES", cx, 30, teal);
    }

    const unsigned rows = menuRowCount();
    const int offset = menuScroll();
    const int maxScroll = menuMaxScroll(rows);
    const int thumbHeight = menuListHeight * menuListHeight / (menuListHeight + maxScroll);
    const int thumbY = menuListTop + (menuListHeight - thumbHeight) * offset / maxScroll;
    constexpr int left = cx - menuWidth / 2;
    constexpr int scrollbarX = 216;
    const bool buffered = sprite.getBuffer();
    for (int top = menuListTop; top < menuListBottom; top += valueHeight) {
        const int height = std::min(valueHeight, menuListBottom - top);
        const int x = buffered ? 0 : left;
        const int y = buffered ? 0 : top;
        if (buffered) canvas = &sprite;
        canvas->setClipRect(x, y, menuWidth, height);
        canvas->fillRect(x, y, menuWidth, height, background);
        for (unsigned row = 0; row < rows; ++row) {
            const int center = menuRowY(row) - offset;
            if (center + menuRowHeight / 2 <= top || center - menuRowHeight / 2 >= top + height) continue;
            drawMenuRow(row, x + menuWidth / 2, y + center - top);
        }
        if (screen == Screen::GaugePages && pageDrag.active()) {
            const int center = std::clamp(pageDrag.fingerY - pageDrag.grabOffset,
                                          menuListTop, menuListBottom - 1);
            if (center + menuRowHeight / 2 > top && center - menuRowHeight / 2 < top + height) {
                drawGaugePageRow(gaugePages.order[pageDrag.from], x + menuWidth / 2, y + center - top, true);
            }
        }
        canvas->fillRoundRect(x + scrollbarX - left, y + menuListTop - top, 3, menuListHeight, 1, card);
        canvas->fillRoundRect(x + scrollbarX - left, y + thumbY - top, 3, thumbHeight, 1, muted);
        canvas->clearClipRect();
        if (buffered) {
            canvas = &display;
            display.setClipRect(left, top, menuWidth, height);
            sprite.pushSprite(left, top);
            display.waitDMA();
            display.clearClipRect();
        }
    }
    backButton(menuFooterY, menuFooterWidth, menuFooterHeight);
}

void drawMenu() {
    switch (screen) {
        case Screen::Setup:
        case Screen::GaugePages: drawScrollMenu(); break;
        case Screen::Rotation:
            small("ROTATION", cx, 30, teal);
            for (unsigned index = 0; index < rotationCount; ++index) {
                button(rotationLabels[index], rotationButtonX(index), rotationButtonY(index),
                       rotationButtonWidth, rotationButtonHeight, index == screenRotation ? teal : white);
            }
            button("Back", cx, rotationBackY, 88, 30);
            break;
        case Screen::Bluetooth:
            small("BLUETOOTH", cx, 29, teal);
            small(adapterLabel(), cx, 50, white);
            small(statusLabel(linkView.state), cx, 69);
            button("Scan", 73, 103, 82, 32);
            button(paused ? "Resume" : "Pause", 167, 103, 82, 32);
            button("Reconnect", cx, 141, 150, 30);
            button("Forget pairing", cx, 175, 140, 28);
            button("Back", cx, 207, 72, 24);
            break;
        case Screen::Adapters:
            small("SELECT WICAN", cx, 30, teal);
            if (linkView.state == LinkState::Scanning) small("Scanning...", cx, 111);
            else if (!linkView.adapterCount) small("No WiCAN found", cx, 111);
            for (unsigned i = 0; i < 3 && i + listStart < linkView.adapterCount; ++i) {
                button(linkView.adapters[i + listStart], cx, 70 + 37 * i, 164, 30);
            }
            if (linkView.adapterCount > 3) small("Swipe up or down for more", cx, 164);
            button("Rescan", 79, 190, 75, 28);
            button("Back", 161, 190, 75, 28);
            break;
        case Screen::Window: {
            small("RANGE WINDOW", cx, 37, teal);
            char label[22];
            snprintf(label, sizeof(label), "%u km", windowKm);
            textAt(label, cx, 88, labelFont, white);
            button("- 5 km", 68, 139, 81, 37);
            button("+ 5 km", 172, 139, 81, 37);
            backButton(192, 92, 29);
            break;
        }
        case Screen::ConsumptionWindow: {
            small("CONS WINDOW", cx, 37, teal);
            char label[4];
            snprintf(label, sizeof(label), "%d", consumptionSeconds);
            textAt(label, cx, 81, valueFont, white);
            small("seconds", cx, 111);
            button("-5", 52, 150, 41, 34);
            button("-1", 97, 150, 41, 34);
            button("+1", 143, 150, 41, 34);
            button("+5", 188, 150, 41, 34);
            backButton(197, 92, 29);
            break;
        }
        case Screen::Passkey: {
            small("BLE PASSCODE", cx, 23, teal);
            char entry[] = "______";
            memcpy(entry, digits, digitCount);
            small(entry, cx, 43, white);
            const char* keys[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "Del", "0", "OK"};
            for (int i = 0; i < 12; ++i) {
                button(keys[i], 70 + 50 * (i % 3), 69 + 36 * (i / 3), 43, 30);
            }
            button("Cancel", cx, 209, 80, 24);
            break;
        }
        case Screen::Forget:
            small("FORGET PAIRING?", cx, 48, teal);
            small(adapterLabel(), cx, 79, white);
            button("Forget", cx, 126, 124, 34, amber);
            button("Cancel", cx, 175, 120, 32);
            break;
        case Screen::ResetDrive:
            small("RESET DRIVE DATA?", cx, 44, teal);
            small(resetDriveFailed ? "Couldn't save the reset" : "Clear consumption history?",
                  cx, 80, resetDriveFailed ? amber : white);
            button(resetDriveFailed ? "Retry" : "Reset", cx, 126, 124, 34, amber);
            button("Cancel", cx, 175, 120, 32);
            break;
        default: break;
    }
}

void redraw() {
    static Screen lastScreen = Screen::Setup;
    const bool newFace = screen != lastScreen;
    const uint32_t now = millis();
    int queuedDirection = 0;
    if (slide.direction && now - slide.started >= slideDuration) {
        page = slide.to.page;
        queuedDirection = slide.queuedDirection;
        slide = {};
    }
    display.startWrite();
    if (newFace || (screen != Screen::Gauge && !isScrollMenu())) display.fillScreen(background);
    if (screen == Screen::Gauge) {
        if (slide.direction && !newFace) drawSlide(now);
        else drawGauge(newFace);
    }
    else drawMenu();
    display.endWrite();
    lastScreen = screen;
    lastDraw = now;
    dirty = false;
    if (queuedDirection) beginSlide(queuedDirection);
}

void open(Screen next) {
    if (next != Screen::Gauge) slide = {};
    if (screen == Screen::GaugePages && next != screen) pageDrag = {};
    if (screen == Screen::Gauge && next == Screen::Setup) {
        setupScroll = 0;
        showSoh = false;
    }
    if (next == Screen::ResetDrive) resetDriveFailed = false;
    screen = next;
    dirty = true;
}

void applyScreenRotation(uint8_t quarterTurns) {
    screenRotation = quarterTurns;
    display.setRotation(quarterTurns);
    touch.setRotation(quarterTurns);
    dirty = true;
}

void toggleSimulation() {
    if (!simulated) saveHistory();
    simulated = !simulated;
    if (!simulated) paused = false;
    previousMotion = {};
    rollingConsumption.reset();
    demoStart = millis();
    wican.simulate(simulated);
    linkView = wican.view();
    dirty = true;
}

void startScan() {
    if (simulated) toggleSimulation();
    paused = false;
    listStart = 0;
    wican.scan();
    linkView = wican.view();
    open(Screen::Adapters);
}

void chooseAdapter(unsigned index) {
    if (index >= linkView.adapterCount) return;
    strlcpy(adapter, linkView.adapters[index], sizeof(adapter));
    if (hasStore) store.putString("adapter", adapter);
    paused = false;
    wican.select(adapter);
    open(Screen::Bluetooth);
}

void handlePasskey(const TouchEvent& event) {
    if (hit(event, cx, 209, 80, 24)) {
        memset(digits, 0, sizeof(digits));
        digitCount = 0;
        paused = true;
        wican.cancelPairing();
        linkView = wican.view();
        open(Screen::Bluetooth);
        return;
    }
    const char keys[] = "123456789D0O";
    for (int i = 0; i < 12; ++i) {
        if (!hit(event, 70 + 50 * (i % 3), 69 + 36 * (i / 3), 43, 30)) continue;
        if (keys[i] == 'D' && digitCount) {
            digits[--digitCount] = '\0';
        } else if (keys[i] == 'O' && digitCount == 6) {
            wican.enterPasskey(strtoul(digits, nullptr, 10));
            memset(digits, 0, sizeof(digits));
            digitCount = 0;
        } else if (keys[i] >= '0' && keys[i] <= '9' && digitCount < 6) {
            digits[digitCount++] = keys[i];
        }
        dirty = true;
        return;
    }
}

void adjustBrightness(const TouchEvent& event) {
    constexpr int swipeStep = 48;
    const int delta = event.deltaY ? event.deltaY : event.kind == TouchEvent::Up ? -swipeStep : swipeStep;
    const int next = std::clamp(int(brightness) - delta, minBrightness, maxBrightness);
    if (next == brightness) return;
    brightness = uint8_t(next);
    display.setBrightness(brightness);
    brightnessChanged = true;
    brightnessChangedAt = millis();
}

void savePageSettings() {
    if (hasStore) store.putBytes("pageLayout", &gaugePages, sizeof(gaugePages));
}

void updatePageDropTarget() {
    const int center = pageDrag.fingerY - pageDrag.grabOffset + gaugePagesScroll;
    const int row = (center - menuRowY(0) + menuRowSpacing / 2) / menuRowSpacing;
    pageDrag.to = std::clamp(row, 0, int(pageCount) - 1);
    dirty = true;
}

void autoScrollPageDrag() {
    if (!pageDrag.moved) return;
    const uint32_t now = millis();
    if (now - pageDrag.lastScroll < 40) return;
    pageDrag.lastScroll = now;
    constexpr int edge = 18;
    constexpr int step = 6;
    int delta = 0;
    if (pageDrag.fingerY < menuListTop + edge) delta = -step;
    else if (pageDrag.fingerY >= menuListBottom - edge) delta = step;
    const int next = std::clamp(gaugePagesScroll + delta, 0, menuMaxScroll(menuRowCount()));
    if (next == gaugePagesScroll) return;
    gaugePagesScroll = next;
    updatePageDropTarget();
}

void handleScrollMenu(const TouchEvent& event) {
    if (pageDrag.active()) {
        if (event.kind == TouchEvent::HoldDrag) {
            pageDrag.fingerY = event.y;
            pageDrag.moved = true;
            updatePageDropTarget();
        } else if (event.kind == TouchEvent::HoldRelease) {
            if (pageDrag.from != pageDrag.to) {
                auto order = gaugePages.order;
                for (unsigned row = 0; row < pageCount; ++row) order[row] = previewGaugeOrder(row);
                gaugePages.order = order;
                savePageSettings();
            }
            pageDrag = {};
            dirty = true;
        }
        return;
    }

    if (event.kind == TouchEvent::Up || event.kind == TouchEvent::Down ||
        event.kind == TouchEvent::VerticalDrag) {
        int& offset = menuScroll();
        int delta = event.deltaY;
        if (!delta && event.kind == TouchEvent::Up) delta = -menuRowSpacing;
        if (!delta && event.kind == TouchEvent::Down) delta = menuRowSpacing;
        const int next = std::clamp(offset - delta, 0, menuMaxScroll(menuRowCount()));
        if (next != offset) {
            offset = next;
            lastGaugeWarning = false;
            dirty = true;
        }
        return;
    }
    const bool tap = event.kind == TouchEvent::Tap;
    const bool grab = screen == Screen::GaugePages && event.kind == TouchEvent::Hold;
    if (!tap && !grab) return;
    if (tap && hit(event, cx, menuFooterY, menuFooterWidth, menuFooterHeight)) {
        open(screen == Screen::Setup ? Screen::Gauge : Screen::Setup);
        return;
    }
    if (event.y < menuListTop || event.y >= menuListBottom) return;

    for (unsigned row = 0; row < menuRowCount(); ++row) {
        const int center = menuRowY(row) - menuScroll();
        if (!hit(event, cx, center, menuRowWidth, menuRowHeight)) continue;
        if (screen == Screen::Setup) {
            const auto& option = setupOptions[row];
            if (option.action == SetupAction::Simulation) {
                toggleSimulation();
            } else if (option.action == SetupAction::ShowSoh) {
                showSoh = !showSoh;
                dirty = true;
            } else {
                if (option.target == Screen::GaugePages) {
                    gaugePagesScroll = 0;
                    lastGaugeWarning = false;
                }
                open(option.target);
            }
        } else if (row == pageCount) {
            if (tap) {
                const PageSettings defaults;
                if (gaugePages.visible != defaults.visible || gaugePages.order != defaults.order) {
                    gaugePages = defaults;
                    savePageSettings();
                }
                page = firstVisibleGauge();
                gaugePagesScroll = 0;
                lastGaugeWarning = false;
                dirty = true;
            }
        } else if (hit(event, cx - gaugeHandleOffset, center, gaugeHandleWidth, menuRowHeight)) {
            if (grab) {
                pageDrag = {row, row, event.y, event.y - center, millis()};
                lastGaugeWarning = false;
                dirty = true;
            }
        } else if (tap) {
            const uint8_t updated = gaugePages.visible ^ (1u << gaugePages.order[row]);
            lastGaugeWarning = updated == 0;
            if (updated) {
                gaugePages.visible = updated;
                if (!gaugeVisible(page)) page = firstVisibleGauge();
                savePageSettings();
            }
            dirty = true;
        }
        return;
    }
}

void handleTouch(const TouchEvent& event) {
    if (event.kind == TouchEvent::None) return;
    if (screen == Screen::Gauge) {
        if (event.kind == TouchEvent::Left) beginSlide(1);
        else if (event.kind == TouchEvent::Right) beginSlide(-1);
        else if (event.kind == TouchEvent::Up || event.kind == TouchEvent::Down ||
                 event.kind == TouchEvent::VerticalDrag) {
            adjustBrightness(event);
            return;
        }
        else if (event.kind == TouchEvent::Hold && hit(event, cx, cy, 114, 110)) open(Screen::Setup);
        else return;
        dirty = true;
        return;
    }
    if (isScrollMenu()) {
        handleScrollMenu(event);
        return;
    }
    if (screen == Screen::Adapters && (event.kind == TouchEvent::Up || event.kind == TouchEvent::Down)) {
        if (event.kind == TouchEvent::Up && listStart + 3 < linkView.adapterCount) ++listStart;
        if (event.kind == TouchEvent::Down && listStart) --listStart;
        dirty = true;
        return;
    }
    if (event.kind != TouchEvent::Tap) return;
    switch (screen) {
        case Screen::Rotation:
            if (hit(event, cx, rotationBackY, 88, 30)) {
                open(Screen::Setup);
                break;
            }
            for (uint8_t index = 0; index < rotationCount; ++index) {
                if (!hit(event, rotationButtonX(index), rotationButtonY(index),
                         rotationButtonWidth, rotationButtonHeight) || index == screenRotation) continue;
                applyScreenRotation(index);
                if (hasStore) store.putUChar("rotation", index);
                break;
            }
            break;
        case Screen::Bluetooth:
            if (hit(event, 73, 103, 82, 32)) startScan();
            else if (hit(event, 167, 103, 82, 32) && !simulated) {
                paused = !paused;
                wican.pause(paused);
                dirty = true;
            } else if (hit(event, cx, 141, 150, 30) && adapter[0]) {
                if (simulated) toggleSimulation();
                paused = false;
                wican.select(adapter);
            } else if (hit(event, cx, 175, 140, 28) && adapter[0]) open(Screen::Forget);
            else if (hit(event, cx, 207, 72, 24)) open(Screen::Setup);
            break;
        case Screen::Adapters:
            for (unsigned i = 0; i < 3; ++i) {
                if (hit(event, cx, 70 + 37 * i, 164, 30)) chooseAdapter(i + listStart);
            }
            if (hit(event, 79, 190, 75, 28)) startScan();
            else if (hit(event, 161, 190, 75, 28)) {
                wican.pause(paused);
                open(Screen::Bluetooth);
            }
            break;
        case Screen::Window:
            if (hit(event, 68, 139, 81, 37) && windowKm > 10) windowKm -= 5;
            if (hit(event, 172, 139, 81, 37) && windowKm < 200) windowKm += 5;
            if (hit(event, cx, 192, 92, 29)) {
                if (hasStore && store.getUShort("window", 50) != windowKm) store.putUShort("window", windowKm);
                open(Screen::Setup);
            }
            dirty = true;
            break;
        case Screen::ConsumptionWindow: {
            int change = 0;
            if (hit(event, 52, 150, 41, 34)) change = -5;
            else if (hit(event, 97, 150, 41, 34)) change = -1;
            else if (hit(event, 143, 150, 41, 34)) change = 1;
            else if (hit(event, 188, 150, 41, 34)) change = 5;
            if (change) {
                consumptionSeconds = std::clamp(consumptionSeconds + change,
                    RollingConsumption::minSeconds, RollingConsumption::maxSeconds);
                dirty = true;
            } else if (hit(event, cx, 197, 92, 29)) {
                if (hasStore && store.getUChar("consSecs", RollingConsumption::defaultSeconds) != consumptionSeconds) {
                    store.putUChar("consSecs", consumptionSeconds);
                }
                open(Screen::Setup);
            }
            break;
        }
        case Screen::Passkey: handlePasskey(event); break;
        case Screen::Forget:
            if (hit(event, cx, 126, 124, 34)) {
                adapter[0] = 0;
                paused = false;
                if (hasStore) store.remove("adapter");
                wican.forget();
                open(Screen::Bluetooth);
            } else if (hit(event, cx, 175, 120, 32)) open(Screen::Bluetooth);
            break;
        case Screen::ResetDrive:
            if (hit(event, cx, 126, 124, 34)) {
                if (resetDriveData()) open(Screen::Setup);
                else {
                    resetDriveFailed = true;
                    dirty = true;
                }
            } else if (hit(event, cx, 175, 120, 32)) open(Screen::Setup);
            break;
        default: break;
    }
}
}  // namespace

void beginGauge() {
    Serial.begin(115200);
    display.init();
    display.setBrightness(defaultBrightness);
    sprite.setColorDepth(16);
    sprite.createSprite(menuWidth, valueHeight);
    if (smoothLabel.loadFont(&labelData)) labelFont = &smoothLabel;
    if (smoothValue.loadFont(&valueData)) valueFont = &smoothValue;
    if (smoothText.loadFont(&textData)) textFont = &smoothText;
    touch.begin();

    // Keep the original NVS namespace so existing settings and drive history carry over.
    hasStore = store.begin("peugeot-gauge", false);
    if (hasStore) {
        const unsigned saved = store.getUShort("window", 50);
        if (saved >= 10 && saved <= 200 && saved % 5 == 0) windowKm = saved;
        const int savedSeconds = store.getUChar("consSecs", RollingConsumption::defaultSeconds);
        if (savedSeconds >= RollingConsumption::minSeconds &&
            savedSeconds <= RollingConsumption::maxSeconds) consumptionSeconds = savedSeconds;
        const int savedBrightness = store.getUChar("brightness", defaultBrightness);
        brightness = uint8_t(std::clamp(savedBrightness, minBrightness, maxBrightness));
        display.setBrightness(brightness);
        const uint8_t savedRotation = store.getUChar("rotation", 0);
        if (savedRotation < rotationCount) screenRotation = savedRotation;
        // Move the old temperature and voltage bits one place and enable the new pages.
        const uint8_t oldPages = store.getUChar("gaugePages", 0x3f);
        const uint8_t migratedPages = (oldPages & 0x0f) | ((oldPages & 0x30) << 1) |
            (1u << energyPage) | (1u << currentPage);
        const uint8_t savedPages = store.getUChar("gaugePagesV2", migratedPages);
        if (savedPages) gaugePages.visible = savedPages;
        PageSettings savedLayout;
        if (store.getBytesLength("pageLayout") == sizeof(savedLayout) &&
            store.getBytes("pageLayout", &savedLayout, sizeof(savedLayout)) == sizeof(savedLayout) &&
            savedLayout.valid()) gaugePages = savedLayout;
        strlcpy(adapter, store.getString("adapter", "").c_str(), sizeof(adapter));
        restoreHistory();
    }
    page = firstVisibleGauge();
    applyScreenRotation(screenRotation);
    bleReady = wican.begin(adapter);
    if (!bleReady) linkView.state = LinkState::Unavailable;
    redraw();
    Serial.println("e-CMP Gauge ready");
    Serial.printf("Smooth fonts loaded: %u/3\n", unsigned(labelFont == &smoothLabel) +
                  unsigned(valueFont == &smoothValue) + unsigned(textFont == &smoothText));
    Serial.printf("Gauge value buffer: %u-bit, free heap: %u bytes\n",
                  unsigned(sprite.getBuffer() ? sprite.getColorDepth() & 31 : 0),
                  unsigned(ESP.getFreeHeap()));
}

void tickGauge() {
    if (bleReady) {
        const LinkView latest = wican.view();
        if (latest.revision != linkView.revision) {
            linkView = latest;
            if (latest.state == LinkState::Online) lastTelemetry = millis();
            recordMotion(latest);
            if (latest.state == LinkState::Passkey && screen != Screen::Passkey) {
                memset(digits, 0, sizeof(digits));
                digitCount = 0;
                open(Screen::Passkey);
            } else if (latest.state != LinkState::Passkey && screen == Screen::Passkey) {
                memset(digits, 0, sizeof(digits));
                digitCount = 0;
                open(Screen::Bluetooth);
            }
            dirty = true;
        }
        if (linkView.state == LinkState::Online && millis() - lastTelemetry > 4000) {
            linkView.state = LinkState::Reading;
            linkView.sample = {};
            recordMotion(linkView);
            dirty = true;
        }
    }
    handleTouch(isScrollMenu() ? touch.read(14, screen == Screen::GaugePages) : touch.read());
    autoScrollPageDrag();
    if (brightnessChanged && millis() - brightnessChangedAt >= 750) {
        brightnessChanged = false;
        if (hasStore) store.putUChar("brightness", brightness);
    }
    if (!simulated && unsavedKm > 0 &&
        ((unsavedKm >= 1 && millis() - lastSave >= 15000) || millis() - lastSave >= 60000)) {
        saveHistory();
    }
    const uint32_t elapsed = millis() - lastDraw;
    const bool sliding = slide.direction;
    if (sliding ? (dirty || elapsed >= slideFrameInterval) :
        (dirty || (simulated && screen == Screen::Gauge && elapsed >= 150))) redraw();
    delay(sliding ? 2 : 8);
}
