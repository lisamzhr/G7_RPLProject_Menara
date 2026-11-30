#include "config_storage.h"

#if defined(ARDUINO)
#include <Arduino.h>
#include <Preferences.h>
#endif

#if __has_include("secrets.h")
    #include "secrets.h"
#elif __has_include("../../include/secrets.h")
    #include "../../include/secrets.h"
#elif __has_include("../include/secrets.h")
    #include "../include/secrets.h"
#elif __has_include("secrets.example.h")
    #include "secrets.example.h"
#else
    #include "../../include/secrets.example.h"
#endif

static const char* NVS_NAMESPACE = "roofgarden";
static const char* PLACEHOLDER_API_URL = "http://192.168.1.100:8000/api/v1";

static bool isTrimSpace(char c) {
    return (c == ' ' || c == '\t' || c == '\r' || c == '\n');
}

static void copyTrimmed(const char* src, char* dst, size_t dstSize) {
    if (!dst || dstSize == 0) return;
    dst[0] = '\0';
    if (!src) return;

    while (*src != '\0' && isTrimSpace(*src)) {
        src++;
    }
    size_t len = strlen(src);
    while (len > 0 && isTrimSpace(src[len - 1])) {
        len--;
    }
    if (len >= dstSize) {
        len = dstSize - 1;
    }
    if (len > 0) {
        memcpy(dst, src, len);
    }
    dst[len] = '\0';
}

ConfigStorage::ConfigStorage() {}

const char* ConfigStorage::getDefaultApiBaseUrl() {
#ifdef API_BASE_URL
    return API_BASE_URL;
#else
    return "";
#endif
}

bool ConfigStorage::isPlaceholderApiUrl(const char* url) {
    if (!url) return true;
    char trimmed[128];
    copyTrimmed(url, trimmed, sizeof(trimmed));
    if (strlen(trimmed) == 0) {
        return true;
    }
    return strcmp(trimmed, PLACEHOLDER_API_URL) == 0;
}

void ConfigStorage::resolveApiBaseUrl(const char* savedUrl, const char* defaultUrl, char* outUrl, size_t outUrlSize) {
    if (!outUrl || outUrlSize == 0) return;
    outUrl[0] = '\0';

    char trimmedSaved[128];
    char trimmedDefault[128];
    copyTrimmed(savedUrl, trimmedSaved, sizeof(trimmedSaved));
    copyTrimmed(defaultUrl, trimmedDefault, sizeof(trimmedDefault));

    const char* chosen = trimmedSaved;
    if (strlen(trimmedSaved) == 0) {
        chosen = trimmedDefault;
    } else if (isPlaceholderApiUrl(trimmedSaved) && !isPlaceholderApiUrl(trimmedDefault)) {
        chosen = trimmedDefault;
    }

    strncpy(outUrl, chosen, outUrlSize - 1);
    outUrl[outUrlSize - 1] = '\0';
}

const char* ConfigStorage::normalizeApiUrlForStorage(const char* url, const char* defaultUrl) {
    if (!url || strlen(url) == 0) {
        return "";
    }
    if (defaultUrl && strcmp(url, defaultUrl) == 0) {
        return "";
    }
    if (isPlaceholderApiUrl(url) && !isPlaceholderApiUrl(defaultUrl)) {
        return "";
    }
    return url;
}

bool ConfigStorage::isValid(const DeviceConfig& config) {
    if (strlen(config.wifi_ssid) == 0) {
        return false;
    }
    // Filter out default example template placeholder so unconfigured nodes don't fail-connect
    if (strcmp(config.wifi_ssid, "Your_Rooftop_WiFi_SSID") == 0) {
        return false;
    }
    return true;
}

bool ConfigStorage::load(DeviceConfig& outConfig) {
    memset(&outConfig, 0, sizeof(DeviceConfig));
    const char* defaultApiUrl = getDefaultApiBaseUrl();

#if defined(ARDUINO)
    Preferences prefs;
    if (prefs.begin(NVS_NAMESPACE, true)) { // Read-only mode
        String ssid = prefs.getString("ssid", "");
        String pass = prefs.getString("pass", "");
        String url  = prefs.getString("api_url", "");
        prefs.end();

        if (ssid.length() > 0) {
            strncpy(outConfig.wifi_ssid, ssid.c_str(), sizeof(outConfig.wifi_ssid) - 1);
            strncpy(outConfig.wifi_pass, pass.c_str(), sizeof(outConfig.wifi_pass) - 1);
            resolveApiBaseUrl(url.c_str(), defaultApiUrl, outConfig.api_base_url, sizeof(outConfig.api_base_url));
            return isValid(outConfig);
        }
    }
#endif

    // Fall back to compile-time configuration from secrets.h
#ifdef WIFI_SSID
    strncpy(outConfig.wifi_ssid, WIFI_SSID, sizeof(outConfig.wifi_ssid) - 1);
#endif
#ifdef WIFI_PASS
    strncpy(outConfig.wifi_pass, WIFI_PASS, sizeof(outConfig.wifi_pass) - 1);
#endif
    resolveApiBaseUrl("", defaultApiUrl, outConfig.api_base_url, sizeof(outConfig.api_base_url));

    return isValid(outConfig);
}

bool ConfigStorage::save(const DeviceConfig& config) {
#if defined(ARDUINO)
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) { // Read-write mode
        return false;
    }

    const char* apiUrlToStore = normalizeApiUrlForStorage(config.api_base_url, getDefaultApiBaseUrl());
    prefs.putString("ssid", config.wifi_ssid);
    prefs.putString("pass", config.wifi_pass);
    prefs.putString("api_url", apiUrlToStore);
    prefs.end();
    return true;
#else
    return true;
#endif
}

void ConfigStorage::clear() {
#if defined(ARDUINO)
    Preferences prefs;
    if (prefs.begin(NVS_NAMESPACE, false)) {
        prefs.clear();
        prefs.end();
    }
#endif
}
