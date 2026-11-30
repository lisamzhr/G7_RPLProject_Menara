#include <Arduino.h>
#include "../include/config.h"

// If secrets.h does not exist in build, fall back to secrets.example.h
#if __has_include("../include/secrets.h")
    #include "../include/secrets.h"
#else
    #include "../include/secrets.example.h"
#endif

#include "core/reading_buffer.h"
#include "actuators/actuator_manager.h"
#include "net/config_storage.h"
#include "net/wifi_manager.h"
#include "net/api_client.h"
#include "net/time_sync.h"
#include "ui/touch_input.h"
#include "ui/lcd_ui.h"

#if MOCK_ENVIRONMENT
#include "sensors/mock_sensors.h"
#else
#include "sensors/soil_moisture.h"
#include "sensors/dht22.h"
#include "sensors/bh1750.h"
#endif

// Global component instances
ConfigStorage configStorage;
DeviceConfig currentConfig;
WiFiManager wifiManager;
ApiClient apiClient;
TimeSync timeSync(NTP_SERVER, GMT_OFFSET_SEC, DAYLIGHT_OFFSET);
ReadingBuffer readingBuffer(BUFFER_MAX_READINGS);
static const uint8_t ACTUATOR_PINS[ACTUATOR_CHANNEL_COUNT] = {
    RELAY_CH1_PIN, RELAY_CH2_PIN, RELAY_CH3_PIN, RELAY_CH4_PIN
};
static const char* const ACTUATOR_TYPES[ACTUATOR_CHANNEL_COUNT] = {
    "sprinkler", "mister", "grow_light", "shade_net"
};
ActuatorManager actuatorManager(ACTUATOR_PINS, ACTUATOR_TYPES, ACTUATOR_CHANNEL_COUNT, RELAY_ACTIVE_LOW, RELAY_MAX_ON_SECONDS);
TouchInput touchSensor(TOUCH_PIN, TOUCH_ACTIVE_HIGH, TOUCH_DEBOUNCE_MS, TOUCH_LONG_PRESS_MS);
LcdUi lcdUi(LCD_I2C_ADDR, LCD_COLS, LCD_ROWS, I2C_SDA_PIN, I2C_SCL_PIN, LCD_REFRESH_INTERVAL_MS, LCD_BACKLIGHT_TIMEOUT_MS);
UiSnapshot uiSnapshot;

#if MOCK_ENVIRONMENT
MockSensors mockSensors(MOCK_INITIAL_SOIL_PCT, MOCK_SCENARIO_NORMAL);
#else
SoilMoistureSensor soilSensor(SOIL_PIN, SOIL_DRY_RAW, SOIL_WET_RAW, SOIL_SAMPLES_COUNT);
DHTSensor dhtSensor(DHT_PIN, DHT_TYPE);
LightSensor lightSensor(I2C_SDA_PIN, I2C_SCL_PIN);
#endif

unsigned long lastSendMillis = 0;
unsigned long lastCommandPollMillis = 0;
unsigned long lastHeartbeatMillis = 0;
unsigned long wifiDisconnectedSince = 0;

void syncUiSnapshot() {
    uiSnapshot.valve_on = actuatorManager.isAnyOn();
    uiSnapshot.valve_remaining_s = actuatorManager.getMaxRemainingSeconds();
    uiSnapshot.buffered_readings = readingBuffer.size();
    uiSnapshot.buffer_capacity = BUFFER_MAX_READINGS;
    uiSnapshot.wifi_connected = wifiManager.isConnected();
    uiSnapshot.portal_active = wifiManager.isPortalActive();
    uiSnapshot.wifi_rssi = wifiManager.getRSSI();
    strncpy(uiSnapshot.wifi_ssid, wifiManager.getSSID(), sizeof(uiSnapshot.wifi_ssid) - 1);
    uiSnapshot.wifi_ssid[sizeof(uiSnapshot.wifi_ssid) - 1] = '\0';
    strncpy(uiSnapshot.mac_address, apiClient.getMacAddress(), sizeof(uiSnapshot.mac_address) - 1);
    uiSnapshot.mac_address[sizeof(uiSnapshot.mac_address) - 1] = '\0';
}

void printMenu() {
    Serial.println("\n------------------------------------------------------------");
    Serial.println("[RoofGarden Controller] Interactive Serial Shortcuts:");
    Serial.println("  'c' or 'p' -> Launch Wi-Fi Captive Portal for phone setup");
    Serial.println("  'm'        -> Display this sensor node's hardware MAC address");
    Serial.println("  't'        -> Simulate capacitive touch tap (cycle LCD screen)");
    Serial.println("  'F'        -> Factory reset (Clear saved Wi-Fi in NVS)");
#if MOCK_ENVIRONMENT
    Serial.println("  '1' or 'n' -> Switch to NORMAL scenario (Healthy garden)");
    Serial.println("  '2' or 'd' -> Switch to DRY scenario (Trigger auto-watering)");
    Serial.println("  '3' or 'h' -> Switch to HEATWAVE scenario (Heat stress)");
    Serial.println("  '4' or 'w' -> Manual watering pulse (+12% soil moisture)");
    Serial.println("  '5' or 'a' -> Toggle ANOMALY injection (Test backend validation)");
#endif
    Serial.println("  '?' or 's' -> Print current device diagnostics");
    Serial.println("------------------------------------------------------------\n");
}

void setup() {
    Serial.begin(115200);
    delay(500);

    // 1. Check onboard BOOT button (GPIO0) for manual portal trigger
    pinMode(CONFIG_BUTTON_PIN, INPUT_PULLUP);
    bool forcePortal = false;
    if (digitalRead(CONFIG_BUTTON_PIN) == LOW) {
        Serial.println("[Setup] BOOT button is held down. Checking hold duration...");
        unsigned long btnPressStart = millis();
        while (digitalRead(CONFIG_BUTTON_PIN) == LOW) {
            if (millis() - btnPressStart >= (CONFIG_BUTTON_HOLD_SEC * 1000UL)) {
                forcePortal = true;
                Serial.println("[Setup] BOOT button held for 3s -> Launching Wi-Fi Captive Portal!");
                break;
            }
            delay(50);
        }
    }

    // 2. Load Configuration from Flash NVS (with secrets.h fallback)
    bool hasValidCreds = configStorage.load(currentConfig);
    wifiManager.setCredentials(currentConfig.wifi_ssid, currentConfig.wifi_pass);
    apiClient.setConfig(currentConfig.api_base_url);

#if defined(ARDUINO)
    WiFi.mode(WIFI_STA);
    String mac = WiFi.macAddress();
    apiClient.setMacAddress(mac.c_str());
#endif

#if MOCK_ENVIRONMENT
    Serial.println("\n============================================================");
    Serial.println("  ROOFGARDEN ESP32 FIRMWARE - MOCK ENVIRONMENT ACTIVE");
    Serial.printf("  MAC Address:      %s\n", apiClient.getMacAddress());
    Serial.printf("  Target API:       %s\n", currentConfig.api_base_url);
    Serial.printf("  Send Interval:    %u seconds (Fast Mock Telemetry)\n", EFFECTIVE_SEND_INTERVAL_S);
    Serial.printf("  Command Poll:     %u seconds\n", COMMAND_POLL_INTERVAL_S);
    Serial.println("============================================================");
#else
    Serial.println("\n[RoofGarden] Booting ESP32 Sensor Node (Physical Hardware)...");
    Serial.printf("  MAC Address:      %s\n", apiClient.getMacAddress());
    Serial.printf("  Target API:       %s\n", currentConfig.api_base_url);
#endif

    // 3. Initialize Relays FIRST (Safety requirement: force safe OFF state on boot)
    actuatorManager.begin();
    Serial.printf("[RoofGarden] %u-channel actuator relay manager initialized to SAFE OFF state.\n",
                  (unsigned int)actuatorManager.getChannelCount());

    // 3b. Initialize Touch Sensor & 16x2 I2C LCD UI
    touchSensor.begin();
    if (lcdUi.begin(millis())) {
        Serial.printf("[UI] 16x2 I2C LCD detected at 0x%02X.\n", LCD_I2C_ADDR);
        lcdUi.showOverlay("MENARA Node", "Booting...", millis());
    } else {
        Serial.printf("[UI] Warning: 16x2 I2C LCD not detected at 0x%02X.\n", LCD_I2C_ADDR);
    }

    // 4. Initialize Sensors (Physical or Mock)
#if MOCK_ENVIRONMENT
    mockSensors.begin();
    Serial.printf("[Mock] Sensors initialized. Active Scenario: %s\n", mockSensors.getScenarioName());
#else
    soilSensor.begin();
    dhtSensor.begin();
    if (lightSensor.begin()) {
        Serial.println("[RoofGarden] BH1750 Light Sensor ready.");
    } else {
        Serial.println("[RoofGarden] Warning: BH1750 not detected on I2C.");
    }
#endif
    printMenu();

    // 5. Connect to Wi-Fi or Launch Captive Portal
    if (forcePortal || !hasValidCreds) {
        Serial.println("[RoofGarden] No valid Wi-Fi credentials or BOOT triggered. Launching Captive Portal...");
        lcdUi.showOverlay("Wi-Fi Setup Mode", "IP: 4.3.2.1", millis());
        wifiManager.startPortal(currentConfig, PORTAL_AP_SSID_PREFIX);
    } else {
        Serial.print("[RoofGarden] Connecting to Wi-Fi: ");
        Serial.println(currentConfig.wifi_ssid);
        lcdUi.showOverlay("Connecting WiFi", currentConfig.wifi_ssid, millis());
        if (wifiManager.connect(15000)) {
            Serial.println("[RoofGarden] Wi-Fi Connected.");
            timeSync.begin();
        } else {
            Serial.println("[RoofGarden] Wi-Fi connection timed out. Launching Captive Portal for phone setup...");
            lcdUi.showOverlay("Wi-Fi Setup Mode", "IP: 4.3.2.1", millis());
            wifiManager.startPortal(currentConfig, PORTAL_AP_SSID_PREFIX);
        }
    }
}

void handleSerialInput() {
    while (Serial.available() > 0) {
        char ch = (char)Serial.read();
        if (ch == '\r' || ch == '\n' || ch == ' ') continue;

        switch (ch) {
            case 'c':
            case 'p':
            case 'C':
            case 'P':
                Serial.println("[Controller] Manual request to launch Captive Portal.");
                wifiManager.startPortal(currentConfig, PORTAL_AP_SSID_PREFIX);
                break;

            case 'm':
            case 'M':
                Serial.println("\n--- [Sensor Node MAC Address] ---");
                Serial.printf("MAC Address: %s\n", apiClient.getMacAddress());
                Serial.println("Register this MAC address in the RoofGarden web app.");
                Serial.println("---------------------------------\n");
                break;

            case 't':
            case 'T':
                lcdUi.handleTouch(TouchEvent::ShortTap, millis());
                Serial.printf("[UI] Simulated touch tap -> Screen %u/4\n",
                              static_cast<unsigned int>(lcdUi.getCurrentScreen()) + 1);
                break;

            case 'F':
                Serial.println("[Controller] Factory reset requested. Clearing NVS credentials...");
                configStorage.clear();
                memset(&currentConfig, 0, sizeof(DeviceConfig));
                ConfigStorage::resolveApiBaseUrl(
                    "",
                    ConfigStorage::getDefaultApiBaseUrl(),
                    currentConfig.api_base_url,
                    sizeof(currentConfig.api_base_url)
                );
                apiClient.setConfig(currentConfig.api_base_url);
                wifiManager.startPortal(currentConfig, PORTAL_AP_SSID_PREFIX);
                break;

#if MOCK_ENVIRONMENT
            case '1':
            case 'n':
            case 'N':
                mockSensors.setScenario(MOCK_SCENARIO_NORMAL);
                Serial.printf("[Mock Controller] Scenario set to: %s\n", mockSensors.getScenarioName());
                break;

            case '2':
            case 'd':
            case 'D':
                mockSensors.setScenario(MOCK_SCENARIO_DRY);
                Serial.printf("[Mock Controller] Scenario set to: %s\n", mockSensors.getScenarioName());
                break;

            case '3':
            case 'h':
            case 'H':
                mockSensors.setScenario(MOCK_SCENARIO_HEATWAVE);
                Serial.printf("[Mock Controller] Scenario set to: %s\n", mockSensors.getScenarioName());
                break;

            case '4':
            case 'w':
            case 'W':
                mockSensors.manualWaterPulse(12.0f);
                Serial.println("[Mock Controller] Manual watering pulse applied! Moisture increased +12%.");
                break;

            case '5':
            case 'a':
            case 'A': {
                bool newState = !mockSensors.isAnomalyActive();
                mockSensors.triggerAnomaly(newState);
                Serial.printf("[Mock Controller] Anomaly mode: %s\n", newState ? "ENABLED (Out-of-bounds)" : "DISABLED (Normal)");
                break;
            }
#endif

            case '?':
            case 's':
            case 'S': {
                Serial.println("\n--- [Device Diagnostics] ---");
                Serial.printf("MAC Address:      %s\n", apiClient.getMacAddress());
                Serial.printf("API Base URL:     %s\n", apiClient.getBaseUrl());
                Serial.printf("Wi-Fi SSID:       %s\n", wifiManager.getSSID());
                Serial.printf("Wi-Fi Status:     %s (RSSI: %d dBm)\n",
                              wifiManager.isConnected() ? "Connected" : (wifiManager.isPortalActive() ? "Portal (SoftAP)" : "Disconnected"),
                              wifiManager.getRSSI());
                Serial.printf("Portal Active:    %s\n", wifiManager.isPortalActive() ? "YES" : "NO");
                Serial.printf("Actuators Any ON: %s\n", actuatorManager.isAnyOn() ? "YES" : "NO");
                for (size_t i = 0; i < actuatorManager.getChannelCount(); ++i) {
                    const ActuatorChannel* ch = actuatorManager.getChannel(i);
                    if (ch) {
                        Serial.printf("  Ch%u (%-10s GPIO%u): %s (%us rem)\n",
                                      (unsigned int)ch->channel,
                                      ch->type,
                                      (unsigned int)ch->relay.getPin(),
                                      ch->relay.isOn() ? "ON" : "OFF",
                                      (unsigned int)ch->relay.getRemainingSeconds());
                    }
                }
                Serial.printf("Buffered Reads:   %u / %u\n", (unsigned int)readingBuffer.size(), (unsigned int)BUFFER_MAX_READINGS);
                Serial.printf("LCD UI Screen:    %u / 4 (Backlight: %s)\n",
                              static_cast<unsigned int>(lcdUi.getCurrentScreen()) + 1,
                              lcdUi.isBacklightOn() ? "ON" : "OFF");
#if MOCK_ENVIRONMENT
                float t = 0.0f, h = 0.0f;
                mockSensors.readDHT(t, h);
                Serial.printf("Mock Scenario:    %s\n", mockSensors.getScenarioName());
                Serial.printf("Soil Moisture:    %.1f%%\n", mockSensors.readSoilMoisturePct());
                Serial.printf("Air Temp / Hum:   %.1f C / %.1f%%\n", t, h);
                Serial.printf("Solar Lux:        %.0f lx\n", mockSensors.readLux());
                Serial.printf("Battery:          %.2f V\n", mockSensors.readBatteryVoltage());
                Serial.printf("Anomaly Mode:     %s\n", mockSensors.isAnomalyActive() ? "YES" : "NO");
#endif
                Serial.println("----------------------------\n");
                printMenu();
                break;
            }

            default:
                Serial.printf("[Controller] Unknown key: '%c'. Type '?' for menu.\n", ch);
                break;
        }
    }
}

void loop() {
    unsigned long now = millis();

    // 1. Process interactive serial commands & capacitive touch sensor
    handleSerialInput();
    TouchEvent touchEvent = touchSensor.update(now);
    lcdUi.handleTouch(touchEvent, now);

    // 2. If Captive Portal is running, process its network stack
    if (wifiManager.isPortalActive()) {
        wifiManager.updatePortal();
        syncUiSnapshot();
        lcdUi.update(uiSnapshot, now);

        // Check if user submitted new credentials via phone browser
        if (wifiManager.isPortalConfigSaved()) {
            Serial.println("[Portal] New configuration received from phone! Saving to flash NVS...");
            currentConfig = wifiManager.getSavedPortalConfig();
            configStorage.save(currentConfig);

            wifiManager.stopPortal();
            wifiManager.setCredentials(currentConfig.wifi_ssid, currentConfig.wifi_pass);
            apiClient.setConfig(currentConfig.api_base_url);

            Serial.print("[WiFi] Connecting to newly configured Wi-Fi: ");
            Serial.println(currentConfig.wifi_ssid);
            if (wifiManager.connect(15000)) {
                Serial.println("[WiFi] Connected successfully to new network!");
                timeSync.begin();
            } else {
                Serial.println("[WiFi] Failed to connect with new credentials. Re-opening portal.");
                wifiManager.startPortal(currentConfig, PORTAL_AP_SSID_PREFIX);
            }
        }
        delay(10);
        return;
    }

    // Enforce safety cutoff on all actuator relay channels
    actuatorManager.update();

    // Check WiFi health & Network Watchdog
    wifiManager.checkAndReconnect();
    if (!wifiManager.isConnected()) {
        if (wifiDisconnectedSince == 0) {
            wifiDisconnectedSince = now;
        } else if (now - wifiDisconnectedSince > 120000UL) {
            // Safety: if any relay is ON while network has been down > 120s, force OFF immediately
            if (actuatorManager.isAnyOn()) {
                Serial.println("[Safety] Network watchdog triggered: WiFi offline >120s with actuator ON. Cutting off all relays!");
                actuatorManager.emergencyStopAll();
            }
        }
    } else {
        wifiDisconnectedSince = 0;
    }

    // 3. Periodic Sensor Reading & Reporting
    if (now - lastSendMillis >= (EFFECTIVE_SEND_INTERVAL_S * 1000UL) || lastSendMillis == 0) {
        lastSendMillis = now;

        SensorReading reading;
        memset(&reading, 0, sizeof(SensorReading));

        // Get NTP timestamp
        timeSync.getISO8601Timestamp(reading.timestamp, sizeof(reading.timestamp));

#if MOCK_ENVIRONMENT
        // Advance mock simulation physics
        mockSensors.update();

        // Read mock sensors
        reading.soil_moisture_pct = mockSensors.readSoilMoisturePct();
        float temp = 0.0f, hum = 0.0f;
        mockSensors.readDHT(temp, hum);
        reading.temperature_c = temp;
        reading.humidity_pct = hum;
        reading.lux = mockSensors.readLux();
        reading.battery_v = mockSensors.readBatteryVoltage();
        reading.is_valid = !mockSensors.isAnomalyActive();

        Serial.printf("[Mock Sensor] Moisture: %.1f%% | Temp: %.1fC | Hum: %.1f%% | Lux: %.0f lx | Batt: %.2fV | Valid: %s\n",
                      reading.soil_moisture_pct, reading.temperature_c, reading.humidity_pct,
                      reading.lux, reading.battery_v, reading.is_valid ? "true" : "false");
        uiSnapshot.temperature_c = reading.temperature_c;
        uiSnapshot.humidity_pct = reading.humidity_pct;
        uiSnapshot.dht_valid = true;
        uiSnapshot.soil_moisture_pct = reading.soil_moisture_pct;
        uiSnapshot.lux = reading.lux;
        uiSnapshot.has_reading = true;
#else
        // Read physical sensors
        reading.soil_moisture_pct = soilSensor.readMoisturePct();
        float temp = 0.0f, hum = 0.0f;
        bool dhtOk = dhtSensor.read(temp, hum);
        if (dhtOk) {
            reading.temperature_c = temp;
            reading.humidity_pct = hum;
        } else {
            reading.temperature_c = -999.0f;
            reading.humidity_pct = -999.0f;
        }
        float lux = 0.0f;
        bool luxOk = lightSensor.read(lux);
        reading.lux = luxOk ? lux : 0.0f;
        reading.battery_v = 3.95f; // Estimated 1S LiPo voltage
        reading.is_valid = dhtOk && luxOk && (reading.soil_moisture_pct >= 0.0f && reading.soil_moisture_pct <= 100.0f);

        Serial.printf("[Sensor] Moisture: %.1f%% | Temp: %.1fC | Hum: %.1f%% | Lux: %.0f lx | Valid: %s\n",
                      reading.soil_moisture_pct, reading.temperature_c, reading.humidity_pct, reading.lux,
                      reading.is_valid ? "true" : "false");
        uiSnapshot.temperature_c = reading.temperature_c;
        uiSnapshot.humidity_pct = reading.humidity_pct;
        uiSnapshot.dht_valid = dhtOk;
        uiSnapshot.soil_moisture_pct = reading.soil_moisture_pct;
        uiSnapshot.lux = reading.lux;
        uiSnapshot.has_reading = true;
#endif

        // Send or Buffer
        if (wifiManager.isConnected()) {
            // Flush any buffered readings first (always retry, including 4xx e.g. unregistered MAC)
            bool flushFailed = false;
            while (!readingBuffer.isEmpty()) {
                SensorReading buffered;
                if (readingBuffer.peek(buffered)) {
                    if (apiClient.postReading(buffered)) {
                        readingBuffer.pop(buffered);
                        Serial.printf("[Buffer] Flushed 1 buffered reading to backend (%u remaining).\n",
                                      (unsigned int)readingBuffer.size());
                    } else {
                        Serial.printf("[Buffer] Failed to flush buffered reading (%s). Keeping %u reading(s) in buffer to retry next cycle.\n",
                                      apiClient.getLastError(), (unsigned int)readingBuffer.size());
                        flushFailed = true;
                        break;
                    }
                }
            }

            // Send current reading (or buffer directly if queue flush failed to preserve order)
            if (flushFailed) {
                readingBuffer.push(reading);
                Serial.printf("[API] Buffered current reading for retry (%u/%u in buffer).\n",
                              (unsigned int)readingBuffer.size(), (unsigned int)BUFFER_MAX_READINGS);
            } else if (!apiClient.postReading(reading)) {
                uiSnapshot.has_api_attempt = true;
                uiSnapshot.last_api_ok = false;
                readingBuffer.push(reading);
                Serial.printf("[API] Failed to send reading (%s). Buffered for retry (%u/%u in buffer).\n",
                              apiClient.getLastError(), (unsigned int)readingBuffer.size(), (unsigned int)BUFFER_MAX_READINGS);
            } else {
                uiSnapshot.has_api_attempt = true;
                uiSnapshot.last_api_ok = true;
                Serial.println("[API] Sensor telemetry successfully sent to web app.");
            }
        } else {
            readingBuffer.push(reading);
            Serial.printf("[WiFi] Offline. Buffered reading to RAM (%u/%u in buffer).\n",
                          (unsigned int)readingBuffer.size(), (unsigned int)BUFFER_MAX_READINGS);
        }
    }

    // 4. Periodic Command Polling
    if (now - lastCommandPollMillis >= (COMMAND_POLL_INTERVAL_S * 1000UL)) {
        lastCommandPollMillis = now;

        if (wifiManager.isConnected()) {
            ActuatorCommand cmd;
            bool hasCommand = false;
            if (!apiClient.pollPendingCommands(cmd, hasCommand)) {
                Serial.printf("[Command] Failed to poll commands (%s).\n", apiClient.getLastError());
            } else if (hasCommand) {
                Serial.printf("[Command] Received from web app: %s (Type: %s, Ch: %u, Duration: %us)\n",
                              cmd.command,
                              cmd.actuator_type[0] ? cmd.actuator_type : "default",
                              (unsigned int)cmd.channel,
                              cmd.duration_seconds);
                char execTs[32] = {0};
                timeSync.getISO8601Timestamp(execTs, sizeof(execTs));

                char execResult[128] = {0};
                bool execOk = actuatorManager.executeCommand(
                    cmd.channel,
                    cmd.actuator_type,
                    cmd.command,
                    cmd.duration_seconds,
                    execResult,
                    sizeof(execResult)
                );

                if (execOk) {
#if MOCK_ENVIRONMENT
                    if (strcmp(cmd.command, "turn_on") == 0 && ActuatorManager::isIrrigationType(cmd.actuator_type)) {
                        // React physically to irrigation event: replenish mock soil moisture!
                        mockSensors.notifyWatering(cmd.duration_seconds);
                        Serial.printf("[Mock] Irrigation active! Soil moisture replenished by ~%.1f%%.\n",
                                      (float)cmd.duration_seconds * 0.45f);
                    }
#endif
                    if (!apiClient.ackCommand(cmd.command_id, "acked", execResult, execTs)) {
                        Serial.printf("[Command] Failed to acknowledge command %s (%s).\n",
                                      cmd.command_id, apiClient.getLastError());
                    }
                } else {
                    Serial.printf("[Command] Execution failed for %s: %s\n", cmd.command_id, execResult);
                    if (!apiClient.ackCommand(cmd.command_id, "failed", execResult, execTs)) {
                        Serial.printf("[Command] Failed to acknowledge command %s (%s).\n",
                                      cmd.command_id, apiClient.getLastError());
                    }
                }
            }
        }
    }

    // 5. Periodic Node & Actuator Heartbeat
    if (now - lastHeartbeatMillis >= (HEARTBEAT_INTERVAL_S * 1000UL)) {
        lastHeartbeatMillis = now;
        if (wifiManager.isConnected()) {
            ActuatorHeartbeatState states[ACTUATOR_MAX_CHANNELS];
            size_t count = actuatorManager.getChannelCount();
            for (size_t i = 0; i < count; ++i) {
                const ActuatorChannel* ch = actuatorManager.getChannel(i);
                states[i].channel = ch->channel;
                states[i].type = ch->type;
                states[i].is_on = ch->relay.isOn();
                states[i].remaining_seconds = ch->relay.getRemainingSeconds();
            }
            if (!apiClient.sendHeartbeat(states, count, now / 1000UL, wifiManager.getRSSI())) {
                Serial.printf("[Heartbeat] Failed to send heartbeat (%s).\n", apiClient.getLastError());
            }
        }
    }

    syncUiSnapshot();
    lcdUi.update(uiSnapshot, now);

    delay(50);
}
