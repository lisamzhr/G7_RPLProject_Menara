#pragma once

#if defined(ARDUINO)
#include <Arduino.h>
#else
#include <cstdint>
#include <cstddef>
#endif

#include "../core/reading_buffer.h"

struct ActuatorCommand {
    char command_id[40];
    char actuator_id[40];
    char actuator_type[24];
    uint8_t channel;
    char command[20];
    uint32_t duration_seconds;
};

struct ActuatorHeartbeatState {
    uint8_t channel;
    const char* type;
    bool is_on;
    uint32_t remaining_seconds;
};

class ApiClient {
public:
    ApiClient(const char* baseUrl = "", const char* macAddress = "");
    void setConfig(const char* baseUrl, const char* macAddress = nullptr);
    void setMacAddress(const char* macAddress);
    bool postReading(const SensorReading& reading, bool* isRetryable = nullptr);
    bool pollPendingCommands(ActuatorCommand& outCommand, bool& hasCommand);
    bool ackCommand(const char* commandId, const char* status, const char* result, const char* executedAt = nullptr);
    bool sendHeartbeat(const ActuatorHeartbeatState* states,
                       size_t stateCount,
                       unsigned long uptimeSeconds,
                       int wifiRssi);

    const char* getBaseUrl() const;
    const char* getMacAddress() const;
    bool isHttps() const;

    int getLastHttpCode() const;
    const char* getLastError() const;

    static bool shouldRetryStatus(int httpCode);
    static bool extractErrorDetail(const char* responseBody, char* outBuf, size_t outBufSize);
    static void formatHttpError(int httpCode, const char* responseBody, char* outBuf, size_t outBufSize);

private:
    char _baseUrl[128];
    char _macAddress[24];
    int _lastHttpCode;
    char _lastError[256];

    void setLastError(int httpCode, const char* message);
    void clearLastError(int httpCode);
};
