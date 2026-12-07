#pragma once

#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <Wire.h>

class RoundDisplay : public lgfx::LGFX_Device {
public:
    RoundDisplay() {
        auto busConfig = bus.config();
        busConfig.spi_host = SPI2_HOST;
        busConfig.freq_write = 40000000;
        busConfig.pin_sclk = 6;
        busConfig.pin_mosi = 7;
        busConfig.pin_miso = -1;
        busConfig.pin_dc = 2;
        bus.config(busConfig);
        panel.setBus(&bus);

        auto panelConfig = panel.config();
        panelConfig.pin_cs = 10;
        panelConfig.pin_rst = -1;
        panelConfig.pin_busy = -1;
        panelConfig.panel_width = 240;
        panelConfig.panel_height = 240;
        panelConfig.memory_width = 240;
        panelConfig.memory_height = 240;
        panelConfig.readable = false;
        panelConfig.invert = true;
        panelConfig.rgb_order = false;
        panel.config(panelConfig);

        auto lightConfig = light.config();
        lightConfig.pin_bl = 3;
        lightConfig.invert = false;
        lightConfig.freq = 12000;
        light.config(lightConfig);
        panel.setLight(&light);
        setPanel(&panel);
    }

private:
    lgfx::Bus_SPI bus;
    lgfx::Panel_GC9A01 panel;
    lgfx::Light_PWM light;
};

struct TouchEvent {
    enum Kind { None, Tap, Hold, Left, Right, Up, Down, VerticalDrag, HoldDrag, HoldRelease };
    Kind kind = None;
    int x = 0;
    int y = 0;
    int deltaY = 0;
};

class RoundTouch {
public:
    void setRotation(uint8_t quarterTurns) { rotation = quarterTurns; }

    void begin() {
        pinMode(resetPin, OUTPUT);
        digitalWrite(resetPin, LOW);
        delay(12);
        digitalWrite(resetPin, HIGH);
        delay(55);
        Wire.begin(4, 5, 400000);
        Wire.setTimeOut(15);
        writeRegister(0xFE, 1);
        writeRegister(0xFA, 0x70);
        pinMode(interruptPin, INPUT_PULLUP);
        attachInterruptArg(interruptPin, interrupt, this, FALLING);
    }

    TouchEvent read(int verticalThreshold = 38, bool trackHold = false) {
        const uint32_t now = millis();
        if (!pending && (!tracking || now - lastRead < 24)) return {};
        pending = false;
        lastRead = now;
        Wire.beginTransmission(address);
        Wire.write(0x01);
        const bool ok = Wire.endTransmission(false) == 0 &&
                        Wire.requestFrom(address, uint8_t(6)) == 6;
        if (!ok) {
            if (tracking && now - lastContact > 120) {
                tracking = false;
                if (heldDrag) {
                    heldDrag = false;
                    lastAction = now;
                    return {TouchEvent::HoldRelease};
                }
                if (!consumed) return {TouchEvent::Tap, startX, startY};
            }
            return {};
        }

        const uint8_t gesture = Wire.read();
        const uint8_t fingers = Wire.read() & 0x0F;
        const uint8_t xHigh = Wire.read();
        int x = ((xHigh & 0x0F) << 8) | Wire.read();
        const uint8_t yHigh = Wire.read();
        int y = ((yHigh & 0x0F) << 8) | Wire.read();
        const bool validPoint = x < screenSize && y < screenSize;
        const bool contact = fingers && (xHigh >> 6) != 1 && validPoint;
        if (validPoint) rotate(x, y, screenSize - 1);

        if (contact) {
            lastContact = now;
            if (!tracking) {
                tracking = true;
                consumed = false;
                verticalDrag = false;
                heldDrag = false;
                started = now;
                startX = x;
                startY = y;
            }
            if (heldDrag) {
                if (y == lastY) return {};
                lastY = y;
                return {TouchEvent::HoldDrag, x, y};
            }
            if (verticalDrag) {
                const int deltaY = y - lastY;
                lastY = y;
                if (deltaY) return {TouchEvent::VerticalDrag, x, y, deltaY};
                return {};
            }
            if (consumed) return {};
            const int dx = x - startX;
            const int dy = y - startY;
            if (abs(dx) >= 38 && abs(dx) > abs(dy) * 1.3f) {
                consumed = true;
                return {dx > 0 ? TouchEvent::Right : TouchEvent::Left, startX, startY};
            }
            if (abs(dy) >= verticalThreshold && abs(dy) > abs(dx) * 1.3f) {
                consumed = true;
                verticalDrag = true;
                lastY = y;
                return {dy > 0 ? TouchEvent::Down : TouchEvent::Up, startX, startY, dy};
            }
            if ((gesture == 0x0C || now - started >= 650) && abs(dx) < 18 && abs(dy) < 18) {
                consumed = true;
                heldDrag = trackHold;
                lastY = y;
                return {TouchEvent::Hold, startX, startY};
            }
            return {};
        }

        const bool hadContact = tracking;
        tracking = false;
        if (hadContact && consumed) {
            lastAction = now;
            if (heldDrag) {
                heldDrag = false;
                return {TouchEvent::HoldRelease};
            }
            return {};
        }
        if (now - lastAction < 105) return {};
        const int eventX = hadContact ? startX : x;
        const int eventY = hadContact ? startY : y;
        if (!hadContact && !validPoint) return {};
        TouchEvent::Kind kind = TouchEvent::None;
        switch (gesture) {
            case 1: case 2: case 3: case 4: kind = rotatedGesture(gesture); break;
            case 5: kind = TouchEvent::Tap; break;
            case 0x0C: if (!trackHold) kind = TouchEvent::Hold; break;
            default: if (hadContact) kind = TouchEvent::Tap; break;
        }
        if (kind != TouchEvent::None) lastAction = now;
        return {kind, eventX, eventY};
    }

private:
    static constexpr int screenSize = 240;
    static constexpr uint8_t address = 0x15;
    static constexpr int resetPin = 1;
    static constexpr int interruptPin = 0;

    static void IRAM_ATTR interrupt(void* self) { static_cast<RoundTouch*>(self)->pending = true; }

    void rotate(int& x, int& y, int edge) const {
        // Match LovyanGFX's raw-to-display transform. An edge of zero rotates a direction vector.
        const int rawX = x;
        switch (rotation) {
            case 1: x = y; y = edge - rawX; break;
            case 2: x = edge - x; y = edge - y; break;
            case 3: x = edge - y; y = rawX; break;
            default: break;
        }
    }

    TouchEvent::Kind rotatedGesture(uint8_t gesture) const {
        int dx = (gesture == 4) - (gesture == 3);
        int dy = (gesture == 2) - (gesture == 1);
        rotate(dx, dy, 0);
        if (dx) return dx > 0 ? TouchEvent::Right : TouchEvent::Left;
        return dy > 0 ? TouchEvent::Down : TouchEvent::Up;
    }

    void writeRegister(uint8_t reg, uint8_t value) {
        Wire.beginTransmission(address);
        Wire.write(reg);
        Wire.write(value);
        Wire.endTransmission();
    }

    volatile bool pending = false;
    uint8_t rotation = 0;
    bool tracking = false;
    bool consumed = false;
    bool verticalDrag = false;
    bool heldDrag = false;
    uint32_t started = 0;
    uint32_t lastRead = 0;
    uint32_t lastContact = 0;
    uint32_t lastAction = 0;
    int startX = 0;
    int startY = 0;
    int lastY = 0;
};
