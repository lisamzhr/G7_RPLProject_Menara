#pragma once

#if defined(ARDUINO)
#include <Arduino.h>
#else
#include <cstddef>
#include <cstdint>
#endif

#include "relay.h"

constexpr size_t ACTUATOR_MAX_CHANNELS = 4;

struct ActuatorChannel {
    uint8_t channel;
    const char* type;
    RelayActuator relay;
};

class ActuatorManager {
public:
    ActuatorManager(const uint8_t* pins,
                    const char* const* types,
                    size_t count,
                    bool activeLow = true,
                    uint32_t hardMaxSeconds = 60);

    void begin();
    void update();
    void emergencyStopAll();

    bool executeCommand(uint8_t channel,
                        const char* actuatorType,
                        const char* command,
                        uint32_t durationSeconds,
                        char* outResult,
                        size_t outResultSize);

    const ActuatorChannel* findChannel(uint8_t channel, const char* actuatorType) const;
    ActuatorChannel* findChannel(uint8_t channel, const char* actuatorType);

    bool isAnyOn() const;
    uint32_t getMaxRemainingSeconds() const;
    size_t getChannelCount() const;
    const ActuatorChannel* getChannel(size_t index) const;
    ActuatorChannel* getChannel(size_t index);

    static bool isIrrigationType(const char* actuatorType);

private:
    ActuatorChannel _channels[ACTUATOR_MAX_CHANNELS];
    size_t _count;
};
