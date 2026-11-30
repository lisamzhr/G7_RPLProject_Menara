#pragma once

#if defined(ARDUINO)
#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#else
#include <cstddef>
#include <cstdint>
#endif

#include "touch_input.h"

enum class UiScreen : uint8_t {
    Climate = 0,
    SoilLight = 1,
    ActuatorBuffer = 2,
    NetworkNode = 3,
    Count = 4
};

struct UiSnapshot {
    float temperature_c = 0.0f;
    float humidity_pct = 0.0f;
    bool dht_valid = false;

    float soil_moisture_pct = 0.0f;
    float lux = 0.0f;
    bool has_reading = false;

    bool valve_on = false;
    uint32_t valve_remaining_s = 0;

    size_t buffered_readings = 0;
    size_t buffer_capacity = 100;

    bool wifi_connected = false;
    bool portal_active = false;
    int wifi_rssi = 0;
    char wifi_ssid[32] = {0};
    char mac_address[18] = {0};

    bool last_api_ok = false;
    bool has_api_attempt = false;
};

class LcdUi {
public:
    LcdUi(uint8_t i2cAddr = 0x27,
          uint8_t cols = 16,
          uint8_t rows = 2,
          uint8_t sdaPin = 21,
          uint8_t sclPin = 22,
          unsigned long refreshIntervalMs = 1000,
          unsigned long backlightTimeoutMs = 60000);

    bool begin(unsigned long nowMs = 0);
    void showOverlay(const char* line0, const char* line1, unsigned long nowMs = 0);
    void handleTouch(TouchEvent event, unsigned long nowMs);
    void update(const UiSnapshot& snapshot, unsigned long nowMs);
    void setBacklight(bool on, unsigned long nowMs);

    UiScreen getCurrentScreen() const;
    bool isBacklightOn() const;
    bool isInitialized() const;
    const char* getLine0() const;
    const char* getLine1() const;

    static void padLine(const char* src, char dst[17]);
    static void formatScreen(UiScreen screen, const UiSnapshot& s, char outLine0[17], char outLine1[17]);

private:
#if defined(ARDUINO)
    LiquidCrystal_I2C _lcd;
#endif
    uint8_t _i2cAddr;
    uint8_t _cols;
    uint8_t _rows;
    uint8_t _sdaPin;
    uint8_t _sclPin;
    unsigned long _refreshIntervalMs;
    unsigned long _backlightTimeoutMs;

    bool _initialized;
    bool _backlightOn;
    bool _dirty;
    UiScreen _currentScreen;
    unsigned long _lastRefreshMs;
    unsigned long _lastActivityMs;
    char _renderedLine0[17];
    char _renderedLine1[17];

    void writeRow(uint8_t row, const char* line);
};
