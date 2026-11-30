#pragma once

#if defined(ARDUINO)
#include <Arduino.h>
#else
#include <cstdint>
#endif

enum class TouchEvent : uint8_t {
    None = 0,
    ShortTap,
    LongPress
};

class TouchInput {
public:
    TouchInput(uint8_t pin, bool activeHigh = true, unsigned long debounceMs = 50, unsigned long longPressMs = 2000);

    void begin();
    TouchEvent update(unsigned long nowMs);
    TouchEvent processState(bool rawPressed, unsigned long nowMs);
    bool isPressed() const;

#if !defined(ARDUINO)
    void setMockRawState(bool pressed);
#endif

private:
    uint8_t _pin;
    bool _activeHigh;
    unsigned long _debounceMs;
    unsigned long _longPressMs;

    bool _lastRawState;
    unsigned long _lastRawChangeMs;
    bool _stablePressed;
    unsigned long _pressStartMs;
    bool _longPressFired;

#if !defined(ARDUINO)
    bool _mockRawPressed;
#endif
};
