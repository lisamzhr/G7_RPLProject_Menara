#pragma once

#include <cstdint>
#include <cstring>

struct DeviceConfig {
    char wifi_ssid[64];
    char wifi_pass[64];
    char api_base_url[128];
};

class ConfigStorage {
public:
    ConfigStorage();

    /**
     * @brief Load configuration from non-volatile flash (NVS).
     * If NVS is empty, populates from compile-time fallback secrets.
     * @return true if credentials (SSID) are configured.
     */
    bool load(DeviceConfig& outConfig);

    /**
     * @brief Persist configuration into non-volatile flash (NVS).
     * @return true on success.
     */
    bool save(const DeviceConfig& config);

    /**
     * @brief Wipe saved credentials from non-volatile flash (Factory reset).
     */
    void clear();

    /**
     * @brief Check whether configuration contains minimally valid connection info.
     */
    static bool isValid(const DeviceConfig& config);

    /**
     * @brief Return the compile-time default API base URL from secrets.h (or secrets.example.h).
     */
    static const char* getDefaultApiBaseUrl();

    /**
     * @brief Check whether an API URL is empty or the unconfigured example placeholder.
     */
    static bool isPlaceholderApiUrl(const char* url);

    /**
     * @brief Resolve effective API base URL from a saved NVS value and compile-time default.
     * Falls back to defaultUrl if savedUrl is empty or still the example placeholder.
     */
    static void resolveApiBaseUrl(const char* savedUrl, const char* defaultUrl, char* outUrl, size_t outUrlSize);

    /**
     * @brief Normalize API URL before writing to NVS.
     * Returns "" when url matches defaultUrl so future secrets.h updates are not shadowed.
     */
    static const char* normalizeApiUrlForStorage(const char* url, const char* defaultUrl);
};
