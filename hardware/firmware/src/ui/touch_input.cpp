#include "touch_input.h"

TouchInput::TouchInput(uint8_t pin, bool activeHigh, unsigned long debounceMs, unsigned long longPressMs)
    : _pin(pin),
      _activeHigh(activeHigh),
      _debounceMs(debounceMs),
      _longPressMs(longPressMs),
      _lastRawState(false),
      _lastRawChangeMs(0),
      _stablePressed(false),
      _pressStartMs(0),
      _longPressFired(false)
#if !defined(ARDUINO)
      , _mockRawPressed(false)
#endif
{}

void TouchInput::begin() {
#if defined(ARDUINO)
    pinMode(_pin, _activeHigh ? INPUT : INPUT_PULLUP);
#endif
    _lastRawState = false;
    _lastRawChangeMs = 0;
    _stablePressed = false;
    _pressStartMs = 0;
    _longPressFired = false;
}

TouchEvent TouchInput::update(unsigned long nowMs) {
#if defined(ARDUINO)
    bool rawPressed = (digitalRead(_pin) == (_activeHigh ? HIGH : LOW));
#else
    bool rawPressed = _mockRawPressed;
#endif
    return processState(rawPressed, nowMs);
}

TouchEvent TouchInput::processState(bool rawPressed, unsigned long nowMs) {
    if (rawPressed != _lastRawState) {
        _lastRawState = rawPressed;
        _lastRawChangeMs = nowMs;
    }

    if ((nowMs - _lastRawChangeMs) >= _debounceMs && rawPressed != _stablePressed) {
        _stablePressed = rawPressed;
        if (_stablePressed) {
            _pressStartMs = nowMs;
            _longPressFired = false;
        } else {
            if (!_longPressFired) {
                return TouchEvent::ShortTap;
            }
        }
    }

    if (_stablePressed && !_longPressFired && (nowMs - _pressStartMs >= _longPressMs)) {
        _longPressFired = true;
        return TouchEvent::LongPress;
    }

    return TouchEvent::None;
}

bool TouchInput::isPressed() const {
    return _stablePressed;
}

#if !defined(ARDUINO)
void TouchInput::setMockRawState(bool pressed) {
    _mockRawPressed = pressed;
}
#endif
