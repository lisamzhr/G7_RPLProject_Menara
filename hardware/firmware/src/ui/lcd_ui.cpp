#include "lcd_ui.h"

#include <cstdio>
#include <cstring>

LcdUi::LcdUi(uint8_t i2cAddr,
             uint8_t cols,
             uint8_t rows,
             uint8_t sdaPin,
             uint8_t sclPin,
             unsigned long refreshIntervalMs,
             unsigned long backlightTimeoutMs)
    :
#if defined(ARDUINO)
      _lcd(i2cAddr, cols, rows),
#endif
      _i2cAddr(i2cAddr),
      _cols(cols),
      _rows(rows),
      _sdaPin(sdaPin),
      _sclPin(sclPin),
      _refreshIntervalMs(refreshIntervalMs),
      _backlightTimeoutMs(backlightTimeoutMs),
      _initialized(false),
      _backlightOn(true),
      _dirty(true),
      _currentScreen(UiScreen::Climate),
      _lastRefreshMs(0),
      _lastActivityMs(0) {
    padLine("", _renderedLine0);
    padLine("", _renderedLine1);
}

bool LcdUi::begin(unsigned long nowMs) {
#if defined(ARDUINO)
    Wire.begin(_sdaPin, _sclPin);
    Wire.beginTransmission(_i2cAddr);
    bool found = (Wire.endTransmission() == 0);
    if (found) {
        _lcd.init();
        _lcd.backlight();
        _lcd.clear();
    }
    _initialized = found;
#else
    bool found = true;
    _initialized = true;
#endif
    _backlightOn = true;
    _dirty = true;
    _lastActivityMs = nowMs;
    _lastRefreshMs = 0;
    return found;
}

void LcdUi::setBacklight(bool on, unsigned long nowMs) {
    _backlightOn = on;
    if (on) {
        _lastActivityMs = nowMs;
    }
#if defined(ARDUINO)
    if (_initialized) {
        if (on) {
            _lcd.backlight();
        } else {
            _lcd.noBacklight();
        }
    }
#endif
}

void LcdUi::writeRow(uint8_t row, const char* line) {
#if defined(ARDUINO)
    if (_initialized) {
        _lcd.setCursor(0, row);
        _lcd.print(line);
    }
#else
    (void)row;
    (void)line;
#endif
}

void LcdUi::showOverlay(const char* line0, const char* line1, unsigned long nowMs) {
    if (!_backlightOn) {
        setBacklight(true, nowMs);
    } else {
        _lastActivityMs = nowMs;
    }
    padLine(line0 ? line0 : "", _renderedLine0);
    padLine(line1 ? line1 : "", _renderedLine1);
    writeRow(0, _renderedLine0);
    writeRow(1, _renderedLine1);
    _dirty = true;
}

void LcdUi::handleTouch(TouchEvent event, unsigned long nowMs) {
    if (event == TouchEvent::None) {
        return;
    }

    if (event == TouchEvent::LongPress) {
        setBacklight(!_backlightOn, nowMs);
        return;
    }

    // TouchEvent::ShortTap
    if (!_backlightOn) {
        setBacklight(true, nowMs);
        return;
    }

    uint8_t next = (static_cast<uint8_t>(_currentScreen) + 1) % static_cast<uint8_t>(UiScreen::Count);
    _currentScreen = static_cast<UiScreen>(next);
    _lastActivityMs = nowMs;
    _dirty = true;
}

void LcdUi::update(const UiSnapshot& snapshot, unsigned long nowMs) {
    if (_backlightTimeoutMs > 0 && _backlightOn && !snapshot.portal_active) {
        if (nowMs - _lastActivityMs >= _backlightTimeoutMs) {
            setBacklight(false, nowMs);
        }
    }

    if (!_dirty && (nowMs - _lastRefreshMs < _refreshIntervalMs)) {
        return;
    }

    char next0[17];
    char next1[17];
    if (snapshot.portal_active) {
        padLine("Wi-Fi Setup Mode", next0);
        padLine("IP: 192.168.4.1", next1);
    } else {
        formatScreen(_currentScreen, snapshot, next0, next1);
    }

    if (_dirty || std::strncmp(next0, _renderedLine0, 16) != 0) {
        std::memcpy(_renderedLine0, next0, 17);
        writeRow(0, _renderedLine0);
    }
    if (_dirty || std::strncmp(next1, _renderedLine1, 16) != 0) {
        std::memcpy(_renderedLine1, next1, 17);
        writeRow(1, _renderedLine1);
    }

    _lastRefreshMs = nowMs;
    _dirty = false;
}

UiScreen LcdUi::getCurrentScreen() const {
    return _currentScreen;
}

bool LcdUi::isBacklightOn() const {
    return _backlightOn;
}

bool LcdUi::isInitialized() const {
    return _initialized;
}

const char* LcdUi::getLine0() const {
    return _renderedLine0;
}

const char* LcdUi::getLine1() const {
    return _renderedLine1;
}

void LcdUi::padLine(const char* src, char dst[17]) {
    size_t i = 0;
    if (src) {
        while (i < 16 && src[i] != '\0') {
            dst[i] = src[i];
            ++i;
        }
    }
    while (i < 16) {
        dst[i] = ' ';
        ++i;
    }
    dst[16] = '\0';
}

void LcdUi::formatScreen(UiScreen screen, const UiSnapshot& s, char outLine0[17], char outLine1[17]) {
    char tmp0[32] = {0};
    char tmp1[32] = {0};

    switch (screen) {
        case UiScreen::Climate:
            if (s.has_reading && s.dht_valid) {
                std::snprintf(tmp0, sizeof(tmp0), "T:%5.1fC     1/4", s.temperature_c);
                std::snprintf(tmp1, sizeof(tmp1), "H:%5.1f%%", s.humidity_pct);
            } else {
                std::snprintf(tmp0, sizeof(tmp0), "T: --.-C     1/4");
                std::snprintf(tmp1, sizeof(tmp1), "H: --.-%%");
            }
            break;

        case UiScreen::SoilLight:
            if (s.has_reading) {
                std::snprintf(tmp0, sizeof(tmp0), "Soil:%5.1f%%  2/4", s.soil_moisture_pct);
                std::snprintf(tmp1, sizeof(tmp1), "Lux:%6.0f lx", s.lux);
            } else {
                std::snprintf(tmp0, sizeof(tmp0), "Soil: --.-%%  2/4");
                std::snprintf(tmp1, sizeof(tmp1), "Lux:   --- lx");
            }
            break;

        case UiScreen::ActuatorBuffer: {
            if (s.valve_on) {
                uint32_t rem = s.valve_remaining_s > 99 ? 99 : s.valve_remaining_s;
                std::snprintf(tmp0, sizeof(tmp0), "Valve:ON %2us 3/4", static_cast<unsigned int>(rem));
            } else {
                std::snprintf(tmp0, sizeof(tmp0), "Valve:OFF    3/4");
            }

            const char* apiTag = "---";
            if (s.has_api_attempt) {
                apiTag = s.last_api_ok ? "OK " : "ERR";
            }
            size_t bufCount = s.buffered_readings > 999 ? 999 : s.buffered_readings;
            size_t bufCap = s.buffer_capacity > 999 ? 999 : s.buffer_capacity;
            std::snprintf(tmp1, sizeof(tmp1), "Buf:%3u/%-3u  %s",
                          static_cast<unsigned int>(bufCount),
                          static_cast<unsigned int>(bufCap),
                          apiTag);
            break;
        }

        case UiScreen::NetworkNode:
        default: {
            if (s.wifi_connected) {
                std::snprintf(tmp0, sizeof(tmp0), "WiFi:%4ddBm 4/4", s.wifi_rssi);
            } else {
                std::snprintf(tmp0, sizeof(tmp0), "WiFi:Offline 4/4");
            }

            char compactMac[13] = {0};
            size_t mIdx = 0;
            for (size_t i = 0; s.mac_address[i] != '\0' && mIdx < 12; ++i) {
                if (s.mac_address[i] != ':') {
                    compactMac[mIdx++] = s.mac_address[i];
                }
            }
            if (mIdx == 0) {
                std::snprintf(tmp1, sizeof(tmp1), "MAC:------------");
            } else {
                compactMac[mIdx] = '\0';
                std::snprintf(tmp1, sizeof(tmp1), "MAC:%s", compactMac);
            }
            break;
        }
    }

    padLine(tmp0, outLine0);
    padLine(tmp1, outLine1);
}
