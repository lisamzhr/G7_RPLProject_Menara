#include "actuator_manager.h"
#include <cstdio>
#include <cstring>

static uint8_t resolveChannelIndexForType(const char* actuatorType) {
    if (!actuatorType || actuatorType[0] == '\0') {
        return 0;
    }
    if (strcmp(actuatorType, "sprinkler") == 0 ||
        strcmp(actuatorType, "valve") == 0 ||
        strcmp(actuatorType, "pump") == 0) {
        return 1;
    }
    if (strcmp(actuatorType, "mister") == 0) {
        return 2;
    }
    if (strcmp(actuatorType, "grow_light") == 0) {
        return 3;
    }
    if (strcmp(actuatorType, "shade_net") == 0) {
        return 4;
    }
    return 0;
}

ActuatorManager::ActuatorManager(const uint8_t* pins,
                                 const char* const* types,
                                 size_t count,
                                 bool activeLow,
                                 uint32_t hardMaxSeconds)
    : _channels{
          {1, "sprinkler", RelayActuator(0, activeLow, hardMaxSeconds)},
          {2, "mister", RelayActuator(0, activeLow, hardMaxSeconds)},
          {3, "grow_light", RelayActuator(0, activeLow, hardMaxSeconds)},
          {4, "shade_net", RelayActuator(0, activeLow, hardMaxSeconds)},
      },
      _count(count > ACTUATOR_MAX_CHANNELS ? ACTUATOR_MAX_CHANNELS : count) {
    for (size_t i = 0; i < _count; ++i) {
        uint8_t chNum = static_cast<uint8_t>(i + 1);
        const char* chType = (types && types[i]) ? types[i] : "sprinkler";
        uint8_t pin = pins ? pins[i] : 0;
        _channels[i] = ActuatorChannel{chNum, chType, RelayActuator(pin, activeLow, hardMaxSeconds)};
    }
}

void ActuatorManager::begin() {
    for (size_t i = 0; i < _count; ++i) {
        _channels[i].relay.begin();
    }
}

void ActuatorManager::update() {
    for (size_t i = 0; i < _count; ++i) {
        _channels[i].relay.update();
    }
}

void ActuatorManager::emergencyStopAll() {
    for (size_t i = 0; i < _count; ++i) {
        _channels[i].relay.turnOff();
    }
}

const ActuatorChannel* ActuatorManager::findChannel(uint8_t channel, const char* actuatorType) const {
    if (channel >= 1) {
        if (channel <= _count) {
            return &_channels[channel - 1];
        }
        return nullptr;
    }

    if (actuatorType && actuatorType[0] != '\0') {
        uint8_t mapped = resolveChannelIndexForType(actuatorType);
        if (mapped >= 1 && mapped <= _count) {
            return &_channels[mapped - 1];
        }
        return nullptr;
    }

    return (_count > 0) ? &_channels[0] : nullptr;
}

ActuatorChannel* ActuatorManager::findChannel(uint8_t channel, const char* actuatorType) {
    return const_cast<ActuatorChannel*>(
        static_cast<const ActuatorManager*>(this)->findChannel(channel, actuatorType)
    );
}

bool ActuatorManager::executeCommand(uint8_t channel,
                                     const char* actuatorType,
                                     const char* command,
                                     uint32_t durationSeconds,
                                     char* outResult,
                                     size_t outResultSize) {
    auto writeResult = [&](const char* msg) {
        if (outResult && outResultSize > 0) {
            snprintf(outResult, outResultSize, "%s", msg);
        }
    };

    ActuatorChannel* target = findChannel(channel, actuatorType);
    if (!target) {
        writeResult("Unknown actuator channel or unsupported type");
        return false;
    }

    if (!command || command[0] == '\0') {
        writeResult("Missing actuator command");
        return false;
    }

    if (strcmp(command, "turn_on") == 0) {
        if (durationSeconds == 0 || !target->relay.turnOn(durationSeconds)) {
            writeResult("Invalid duration or relay turnOn failed");
            return false;
        }
        if (outResult && outResultSize > 0) {
            snprintf(outResult,
                     outResultSize,
                     "Channel %u (%s) turned ON for %us",
                     static_cast<unsigned int>(target->channel),
                     target->type,
                     static_cast<unsigned int>(target->relay.getTargetDurationSeconds()));
        }
        return true;
    }

    if (strcmp(command, "turn_off") == 0) {
        target->relay.turnOff();
        if (outResult && outResultSize > 0) {
            snprintf(outResult,
                     outResultSize,
                     "Channel %u (%s) turned OFF",
                     static_cast<unsigned int>(target->channel),
                     target->type);
        }
        return true;
    }

    writeResult("Unsupported command");
    return false;
}

bool ActuatorManager::isAnyOn() const {
    for (size_t i = 0; i < _count; ++i) {
        if (_channels[i].relay.isOn()) {
            return true;
        }
    }
    return false;
}

uint32_t ActuatorManager::getMaxRemainingSeconds() const {
    uint32_t maxRem = 0;
    for (size_t i = 0; i < _count; ++i) {
        uint32_t rem = _channels[i].relay.getRemainingSeconds();
        if (rem > maxRem) {
            maxRem = rem;
        }
    }
    return maxRem;
}

size_t ActuatorManager::getChannelCount() const {
    return _count;
}

const ActuatorChannel* ActuatorManager::getChannel(size_t index) const {
    if (index >= _count) {
        return nullptr;
    }
    return &_channels[index];
}

ActuatorChannel* ActuatorManager::getChannel(size_t index) {
    if (index >= _count) {
        return nullptr;
    }
    return &_channels[index];
}

bool ActuatorManager::isIrrigationType(const char* actuatorType) {
    if (!actuatorType || actuatorType[0] == '\0') {
        return true;
    }
    return (strcmp(actuatorType, "sprinkler") == 0 ||
            strcmp(actuatorType, "valve") == 0 ||
            strcmp(actuatorType, "pump") == 0 ||
            strcmp(actuatorType, "mister") == 0);
}
